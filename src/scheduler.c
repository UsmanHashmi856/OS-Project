#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <time.h>
#include <pthread.h>
#include <semaphore.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include "common.h"

typedef struct {
    char label[MAX_ID_LEN];
    int start_time;
    int end_time;
} GanttBlock;

typedef struct {
    char algo_name[32];
    int quantum;
    double avg_waiting;
    double avg_turnaround;
    double avg_response;
    int context_switches;
} SummaryResult;

// Global shared state for a simulation run
static Job jobs[MAX_JOBS];
static int num_jobs = 0;
static int current_time = 0;
static int completed_jobs = 0;
static int simulation_done = 0;

// Ready Queue (FIFO circular buffer storing job indices)
static int ready_queue[MAX_JOBS * 4];
static int rq_front = 0;
static int rq_rear = 0;
static int rq_count = 0;

// Synchronization primitives
static pthread_mutex_t state_mutex = PTHREAD_MUTEX_INITIALIZER;
static sem_t run_sem[MAX_JOBS];
static sem_t done_sem;
static sem_t tick_sem; // Synchronizes arrival thread with dispatcher clock ticks

// Logger pipe
static int pipe_fd[2];
static pid_t logger_pid = -1;

// Gantt chart storage
static GanttBlock gantt[MAX_GANTT];
static int gantt_count = 0;

static void log_event(const char *msg) {
    if (pipe_fd[1] != -1) {
        ssize_t res = write(pipe_fd[1], msg, strlen(msg));
        (void)res;
    }
}

static void enqueue_rq(int job_idx) {
    ready_queue[rq_rear] = job_idx;
    rq_rear = (rq_rear + 1) % (MAX_JOBS * 4);
    rq_count++;
}

static int dequeue_rq(void) {
    if (rq_count == 0) return -1;
    int idx = ready_queue[rq_front];
    rq_front = (rq_front + 1) % (MAX_JOBS * 4);
    rq_count--;
    return idx;
}

static void remove_from_rq(int job_idx) {
    int new_q[MAX_JOBS * 4];
    int new_count = 0;
    while (rq_count > 0) {
        int idx = dequeue_rq();
        if (idx != job_idx) {
            new_q[new_count++] = idx;
        }
    }
    rq_front = 0;
    rq_rear = 0;
    rq_count = 0;
    for (int i = 0; i < new_count; i++) {
        enqueue_rq(new_q[i]);
    }
}

// Tie-breaking helper: earlier arrival time, then lexicographically smaller job ID
static int compare_tie(int a, int b) {
    if (jobs[a].arrival_time != jobs[b].arrival_time) {
        return (jobs[a].arrival_time < jobs[b].arrival_time) ? -1 : 1;
    }
    return strcmp(jobs[a].id, jobs[b].id);
}

// Parse and validate input file
static int parse_jobs(const char *filename, Job out_jobs[], int *out_count) {
    FILE *fp = fopen(filename, "r");
    if (!fp) {
        fprintf(stderr, "Error: Cannot open input file '%s'.\n", filename);
        return -1;
    }

    char line[256];
    int count = 0;
    int line_num = 0;

    while (fgets(line, sizeof(line), fp)) {
        line_num++;
        char *p = line;
        while (isspace((unsigned char)*p)) p++;
        if (*p == '\0' || *p == '#') continue;

        char id[MAX_ID_LEN];
        int arr, burst;
        char extra[32];
        int scanned = sscanf(p, "%31s %d %d %31s", id, &arr, &burst, extra);
        if (scanned != 3) {
            fprintf(stderr, "Error: Malformed input at line %d.\n", line_num);
            fclose(fp);
            return -1;
        }
        if (arr < 0 || burst <= 0) {
            fprintf(stderr, "Error: Invalid arrival (%d) or burst (%d) at line %d.\n", arr, burst, line_num);
            fclose(fp);
            return -1;
        }
        for (int i = 0; i < count; i++) {
            if (strcmp(out_jobs[i].id, id) == 0) {
                fprintf(stderr, "Error: Duplicate job ID '%s' at line %d.\n", id, line_num);
                fclose(fp);
                return -1;
            }
        }
        if (count >= MAX_JOBS) {
            fprintf(stderr, "Error: Maximum job limit (%d) exceeded.\n", MAX_JOBS);
            fclose(fp);
            return -1;
        }

        memset(&out_jobs[count], 0, sizeof(Job));
        strcpy(out_jobs[count].id, id);
        out_jobs[count].arrival_time = arr;
        out_jobs[count].burst_time = burst;
        out_jobs[count].remaining_time = burst;
        out_jobs[count].first_start_time = -1;
        count++;
    }

    fclose(fp);
    if (count == 0) {
        fprintf(stderr, "Error: Input file '%s' contains no valid jobs.\n", filename);
        return -1;
    }

    *out_count = count;
    return 0;
}

// Job thread function: blocks until dispatcher posts run_sem[idx], executes 1 time unit
static void *job_thread_fn(void *arg) {
    int idx = *(int *)arg;
    free(arg);

    while (1) {
        sem_wait(&run_sem[idx]);

        pthread_mutex_lock(&state_mutex);
        if (simulation_done || jobs[idx].finished) {
            pthread_mutex_unlock(&state_mutex);
            break;
        }
        int t = current_time;
        int rem = jobs[idx].remaining_time;
        char id_copy[MAX_ID_LEN];
        strcpy(id_copy, jobs[idx].id);
        pthread_mutex_unlock(&state_mutex);

        printf("[t=%d] %s running (remaining %d)\n", t, id_copy, rem);
        fflush(stdout);

        // Simulate 1 unit of CPU burst
        struct timespec ts = {0, TIME_UNIT_US * 1000L}; nanosleep(&ts, NULL);

        sem_post(&done_sem);
    }
    return NULL;
}

// Arrival thread function: releases jobs into Ready Queue at their arrival time
static void *arrival_thread_fn(void *arg) {
    (void)arg;
    while (1) {
        sem_wait(&tick_sem);

        pthread_mutex_lock(&state_mutex);
        if (simulation_done) {
            pthread_mutex_unlock(&state_mutex);
            break;
        }

        // Check arrivals in deterministic order (sorted by job ID if same arrival time)
        int arrived_indices[MAX_JOBS];
        int arr_cnt = 0;
        for (int i = 0; i < num_jobs; i++) {
            if (!jobs[i].arrived && jobs[i].arrival_time == current_time) {
                arrived_indices[arr_cnt++] = i;
            }
        }
        // Sort simultaneous arrivals by job ID
        for (int i = 0; i < arr_cnt - 1; i++) {
            for (int j = i + 1; j < arr_cnt; j++) {
                if (strcmp(jobs[arrived_indices[i]].id, jobs[arrived_indices[j]].id) > 0) {
                    int tmp = arrived_indices[i];
                    arrived_indices[i] = arrived_indices[j];
                    arrived_indices[j] = tmp;
                }
            }
        }

        for (int k = 0; k < arr_cnt; k++) {
            int idx = arrived_indices[k];
            jobs[idx].arrived = 1;
            enqueue_rq(idx);

            char msg[128];
            snprintf(msg, sizeof(msg), "[t=%d] Job %s arrived (burst=%d)\n",
                     current_time, jobs[idx].id, jobs[idx].burst_time);
            log_event(msg);
        }

        pthread_mutex_unlock(&state_mutex);
        sem_post(&done_sem); // Signal dispatcher that arrivals for current_time are processed
    }
    return NULL;
}

static void record_gantt(const char *label, int start_t, int end_t) {
    if (gantt_count > 0 && strcmp(gantt[gantt_count - 1].label, label) == 0 &&
        gantt[gantt_count - 1].end_time == start_t) {
        gantt[gantt_count - 1].end_time = end_t;
    } else if (gantt_count < MAX_GANTT) {
        strcpy(gantt[gantt_count].label, label);
        gantt[gantt_count].start_time = start_t;
        gantt[gantt_count].end_time = end_t;
        gantt_count++;
    }
}

static void print_gantt_chart(void) {
    printf("\nGantt Chart:\n ");
    for (int i = 0; i < gantt_count; i++) {
        printf("+-------");
    }
    printf("+\n |");
    for (int i = 0; i < gantt_count; i++) {
        printf(" %-5s |", gantt[i].label);
    }
    printf("\n ");
    for (int i = 0; i < gantt_count; i++) {
        printf("+-------");
    }
    printf("+\n ");
    for (int i = 0; i < gantt_count; i++) {
        printf("%-8d", gantt[i].start_time);
    }
    if (gantt_count > 0) {
        printf("%d\n", gantt[gantt_count - 1].end_time);
    }
}

// Select next job from Ready Queue based on algorithm
static int select_next_job(const char *algo, int current_job, int rr_slice_used, int quantum) {
    if (strcmp(algo, "fcfs") == 0) {
        if (current_job != -1 && !jobs[current_job].finished) return current_job;
        if (rq_count == 0) return -1;
        // Pick earliest arrival in ready queue
        int best = ready_queue[rq_front];
        for (int i = 1; i < rq_count; i++) {
            int idx = ready_queue[(rq_front + i) % (MAX_JOBS * 4)];
            if (compare_tie(idx, best) < 0) best = idx;
        }
        remove_from_rq(best);
        return best;
    }
    else if (strcmp(algo, "sjf") == 0) {
        if (current_job != -1 && !jobs[current_job].finished) return current_job;
        if (rq_count == 0) return -1;
        int best = ready_queue[rq_front];
        for (int i = 1; i < rq_count; i++) {
            int idx = ready_queue[(rq_front + i) % (MAX_JOBS * 4)];
            if (jobs[idx].burst_time < jobs[best].burst_time ||
               (jobs[idx].burst_time == jobs[best].burst_time && compare_tie(idx, best) < 0)) {
                best = idx;
            }
        }
        remove_from_rq(best);
        return best;
    }
    else if (strcmp(algo, "srtf") == 0) {
        // Evaluate running job + all ready queue jobs
        int best = -1;
        if (current_job != -1 && !jobs[current_job].finished) {
            best = current_job;
        }
        for (int i = 0; i < rq_count; i++) {
            int idx = ready_queue[(rq_front + i) % (MAX_JOBS * 4)];
            if (best == -1) {
                best = idx;
            } else if (jobs[idx].remaining_time < jobs[best].remaining_time) {
                best = idx;
            } else if (jobs[idx].remaining_time == jobs[best].remaining_time && best != current_job) {
                // Keep running job on tie; otherwise break tie by arrival/ID
                if (compare_tie(idx, best) < 0) best = idx;
            }
        }
        if (best != -1 && best != current_job) {
            if (current_job != -1 && !jobs[current_job].finished) {
                enqueue_rq(current_job);
            }
            remove_from_rq(best);
        }
        return best;
    }
    else if (strcmp(algo, "rr") == 0) {
        if (current_job != -1 && !jobs[current_job].finished) {
            if (rr_slice_used < quantum) {
                return current_job;
            } else {
                // Quantum expired: newly arrived jobs at current_time are already in ready_queue,
                // so enqueueing current_job now places it AFTER newly arrived jobs.
                enqueue_rq(current_job);
            }
        }
        return dequeue_rq();
    }
    return -1;
}

static SummaryResult run_simulation(const Job base_jobs[], int count, const char *algo, int quantum, int invoke_report) {
    // Reset simulation state
    pthread_mutex_lock(&state_mutex);
    num_jobs = count;
    for (int i = 0; i < num_jobs; i++) {
        jobs[i] = base_jobs[i];
    }
    current_time = 0;
    completed_jobs = 0;
    simulation_done = 0;
    rq_front = rq_rear = rq_count = 0;
    gantt_count = 0;
    pthread_mutex_unlock(&state_mutex);

    sem_init(&done_sem, 0, 0);
    sem_init(&tick_sem, 0, 0);
    for (int i = 0; i < num_jobs; i++) {
        sem_init(&run_sem[i], 0, 0);
    }

    // Start Logger process via pipe + fork + dup2 + exec
    if (pipe(pipe_fd) == -1) {
        perror("pipe");
        exit(1);
    }
    logger_pid = fork();
    if (logger_pid == 0) {
        close(pipe_fd[1]);
        dup2(pipe_fd[0], STDIN_FILENO);
        close(pipe_fd[0]);
        execl("./logger", "logger", NULL);
        perror("execl logger failed");
        exit(1);
    }
    close(pipe_fd[0]);

    char header_log[128];
    snprintf(header_log, sizeof(header_log), "=== SCHEDULER LOG: %s (q=%d) ===\n", algo, quantum);
    log_event(header_log);

    printf("\n>>> Running Algorithm: %s", algo);
    if (strcmp(algo, "rr") == 0) printf(" (quantum = %d)", quantum);
    printf(" <<<\n");

    // Create arrival thread & job threads
    pthread_t arr_tid;
    pthread_t job_tids[MAX_JOBS];
    pthread_create(&arr_tid, NULL, arrival_thread_fn, NULL);

    for (int i = 0; i < num_jobs; i++) {
        int *arg = malloc(sizeof(int));
        *arg = i;
        pthread_create(&job_tids[i], NULL, job_thread_fn, arg);
    }

    int running_job = -1;
    int last_non_idle_job = -1;
    int context_switches = 0;
    int rr_slice_used = 0;

    // Main Dispatcher Loop
    while (1) {
        // 1. Trigger arrival thread for current_time and wait for it
        sem_post(&tick_sem);
        sem_wait(&done_sem);

        pthread_mutex_lock(&state_mutex);
        if (completed_jobs >= num_jobs) {
            pthread_mutex_unlock(&state_mutex);
            break;
        }

        int prev_job = running_job;
        int next_job = select_next_job(algo, running_job, rr_slice_used, quantum);

        // Log preemption if a running job was replaced before finishing
        if (prev_job != -1 && !jobs[prev_job].finished && next_job != prev_job) {
            char msg[128];
            snprintf(msg, sizeof(msg), "[t=%d] Job %s preempted (remaining=%d)\n",
                     current_time, jobs[prev_job].id, jobs[prev_job].remaining_time);
            log_event(msg);
        }

        // Count context switches (only job-to-different-job; ignore first dispatch and IDLE)
        if (next_job != -1) {
            if (last_non_idle_job != -1 && last_non_idle_job != next_job) {
                context_switches++;
                printf("[t=%d] context switch: %s -> %s\n",
                       current_time, jobs[last_non_idle_job].id, jobs[next_job].id);
            }
            if (next_job != prev_job) {
                rr_slice_used = 0;
                char msg[128];
                if (jobs[next_job].first_start_time == -1) {
                    jobs[next_job].first_start_time = current_time;
                    snprintf(msg, sizeof(msg), "[t=%d] Job %s started\n", current_time, jobs[next_job].id);
                } else {
                    snprintf(msg, sizeof(msg), "[t=%d] Job %s resumed (remaining=%d)\n",
                             current_time, jobs[next_job].id, jobs[next_job].remaining_time);
                }
                log_event(msg);
            }
            last_non_idle_job = next_job;
        }

        running_job = next_job;
        pthread_mutex_unlock(&state_mutex);

        if (running_job == -1) {
            // CPU is IDLE for 1 time unit
            printf("[t=%d] CPU IDLE\n", current_time);
            record_gantt("IDLE", current_time, current_time + 1);
            struct timespec ts = {0, TIME_UNIT_US * 1000L}; nanosleep(&ts, NULL);

            pthread_mutex_lock(&state_mutex);
            current_time++;
            pthread_mutex_unlock(&state_mutex);
        } else {
            // Dispatch selected job thread for 1 time unit
            sem_post(&run_sem[running_job]);
            sem_wait(&done_sem);

            pthread_mutex_lock(&state_mutex);
            record_gantt(jobs[running_job].id, current_time, current_time + 1);
            jobs[running_job].remaining_time--;
            rr_slice_used++;
            current_time++;

            if (jobs[running_job].remaining_time == 0) {
                jobs[running_job].finished = 1;
                jobs[running_job].completion_time = current_time;
                completed_jobs++;

                char msg[128];
                snprintf(msg, sizeof(msg), "[t=%d] Job %s finished\n",
                         current_time, jobs[running_job].id);
                log_event(msg);
                running_job = -1;
            }
            pthread_mutex_unlock(&state_mutex);
        }
    }

    // Signal all threads to terminate cleanly
    pthread_mutex_lock(&state_mutex);
    simulation_done = 1;
    pthread_mutex_unlock(&state_mutex);

    sem_post(&tick_sem);
    pthread_join(arr_tid, NULL);

    for (int i = 0; i < num_jobs; i++) {
        sem_post(&run_sem[i]);
        pthread_join(job_tids[i], NULL);
        sem_destroy(&run_sem[i]);
    }
    sem_destroy(&done_sem);
    sem_destroy(&tick_sem);

    // Close logger pipe and wait for logger child process
    close(pipe_fd[1]);
    pipe_fd[1] = -1;
    waitpid(logger_pid, NULL, 0);

    // Compute final metrics
    double sum_tat = 0, sum_wt = 0, sum_rt = 0;
    for (int i = 0; i < num_jobs; i++) {
        jobs[i].turnaround_time = jobs[i].completion_time - jobs[i].arrival_time;
        jobs[i].waiting_time = jobs[i].turnaround_time - jobs[i].burst_time;
        jobs[i].response_time = jobs[i].first_start_time - jobs[i].arrival_time;
        sum_tat += jobs[i].turnaround_time;
        sum_wt += jobs[i].waiting_time;
        sum_rt += jobs[i].response_time;
    }

    SummaryResult res;
    if (strcmp(algo, "rr") == 0) {
        snprintf(res.algo_name, sizeof(res.algo_name), "Round Robin (q=%d)", quantum);
    } else {
        for (size_t i = 0; i <= strlen(algo); i++)
            res.algo_name[i] = (char)toupper((unsigned char)algo[i]);
    }
    res.quantum = (strcmp(algo, "rr") == 0) ? quantum : 0;
    res.avg_turnaround = sum_tat / num_jobs;
    res.avg_waiting = sum_wt / num_jobs;
    res.avg_response = sum_rt / num_jobs;
    res.context_switches = context_switches;

    print_gantt_chart();

    // Write metrics to POSIX Shared Memory and invoke ./report via fork() + exec()
    if (invoke_report) {
        shm_unlink(SHM_NAME);
        sem_unlink(SEM_REPORT_READY);

        sem_t *sem_ready = sem_open(SEM_REPORT_READY, O_CREAT | O_EXCL, 0666, 0);
        int shm_fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0666);
        if (ftruncate(shm_fd, sizeof(SharedReportData)) == -1) {
            perror("ftruncate");
        }
        SharedReportData *shm_ptr = mmap(NULL, sizeof(SharedReportData),
                                         PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);

        strcpy(shm_ptr->algorithm, res.algo_name);
        shm_ptr->quantum = res.quantum;
        shm_ptr->num_jobs = num_jobs;
        for (int i = 0; i < num_jobs; i++) {
            shm_ptr->jobs[i] = jobs[i];
        }
        shm_ptr->avg_turnaround = res.avg_turnaround;
        shm_ptr->avg_waiting = res.avg_waiting;
        shm_ptr->avg_response = res.avg_response;
        shm_ptr->context_switches = res.context_switches;
        shm_ptr->total_time = current_time;

        pid_t rep_pid = fork();
        if (rep_pid == 0) {
            execl("./report", "report", NULL);
            perror("execl report failed");
            exit(1);
        }

        // Notify report process that shared memory is ready
        sem_post(sem_ready);
        waitpid(rep_pid, NULL, 0);

        // Clean up shared memory and semaphore
        munmap(shm_ptr, sizeof(SharedReportData));
        close(shm_fd);
        shm_unlink(SHM_NAME);
        sem_close(sem_ready);
        sem_unlink(SEM_REPORT_READY);
    }

    return res;
}

int main(int argc, char *argv[]) {
    if (argc < 3 || argc > 4) {
        fprintf(stderr, "Usage: %s <input_file> <fcfs|sjf|srtf|rr|all> [quantum]\n", argv[0]);
        return 1;
    }

    const char *input_file = argv[1];
    const char *algo = argv[2];
    int quantum = 0;

    if (strcmp(algo, "rr") == 0 || strcmp(algo, "all") == 0) {
        if (argc < 4) {
            fprintf(stderr, "Error: Algorithm '%s' requires a positive integer quantum.\n", algo);
            return 1;
        }
        quantum = atoi(argv[3]);
        if (quantum <= 0) {
            fprintf(stderr, "Error: Quantum must be > 0.\n");
            return 1;
        }
    } else if (strcmp(algo, "fcfs") != 0 && strcmp(algo, "sjf") != 0 && strcmp(algo, "srtf") != 0) {
        fprintf(stderr, "Error: Unknown algorithm '%s'. Choose fcfs, sjf, srtf, rr, or all.\n", algo);
        return 1;
    }

    Job base_jobs[MAX_JOBS];
    int count = 0;
    if (parse_jobs(input_file, base_jobs, &count) != 0) {
        return 1;
    }

    if (strcmp(algo, "all") == 0) {
        const char *algos[] = {"fcfs", "sjf", "srtf", "rr"};
        SummaryResult results[4];
        for (int i = 0; i < 4; i++) {
            results[i] = run_simulation(base_jobs, count, algos[i], quantum, 1);
        }

        printf("\n================================================================================\n");
        printf(" ALGORITHM COMPARISON TABLE (%s)\n", input_file);
        printf("================================================================================\n");
        printf("%-22s %-15s %-18s %-15s %-16s\n",
               "Algorithm", "Avg Waiting", "Avg Turnaround", "Avg Response", "Context Switches");
        printf("--------------------------------------------------------------------------------\n");
        for (int i = 0; i < 4; i++) {
            printf("%-22s %-15.2f %-18.2f %-15.2f %-16d\n",
                   results[i].algo_name,
                   results[i].avg_waiting,
                   results[i].avg_turnaround,
                   results[i].avg_response,
                   results[i].context_switches);
        }
        printf("================================================================================\n");
    } else {
        run_simulation(base_jobs, count, algo, quantum, 1);
    }

    return 0;
}