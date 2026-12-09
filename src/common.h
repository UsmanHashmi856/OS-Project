#ifndef COMMON_H
#define COMMON_H

#include <semaphore.h>

#define MAX_JOBS 64
#define MAX_ID_LEN 32
#define MAX_GANTT 1024
#define TIME_UNIT_US 150000 // 150 ms per simulated time unit

#define SHM_NAME "/mini_cpu_sched_shm_2117"
#define SEM_REPORT_READY "/mini_cpu_sched_sem_2117"

typedef struct {
    char id[MAX_ID_LEN];
    int arrival_time;
    int burst_time;
    int remaining_time;
    int first_start_time;
    int completion_time;
    int turnaround_time;
    int waiting_time;
    int response_time;
    int arrived;
    int finished;
} Job;

typedef struct {
    char algorithm[32];
    int quantum;
    int num_jobs;
    Job jobs[MAX_JOBS];
    double avg_turnaround;
    double avg_waiting;
    double avg_response;
    int context_switches;
    int total_time;
} SharedReportData;

#endif