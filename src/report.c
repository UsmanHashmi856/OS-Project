#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <semaphore.h>
#include "common.h"

int main(void) {
    sem_t *sem_ready = sem_open(SEM_REPORT_READY, 0);
    if (sem_ready == SEM_FAILED) {
        perror("Report: sem_open failed");
        return 1;
    }

    // Block until scheduler signals that shared memory data is ready
    sem_wait(sem_ready);

    int shm_fd = shm_open(SHM_NAME, O_RDONLY, 0666);
    if (shm_fd == -1) {
        perror("Report: shm_open failed");
        sem_close(sem_ready);
        return 1;
    }

    SharedReportData *data = mmap(NULL, sizeof(SharedReportData), PROT_READ, MAP_SHARED, shm_fd, 0);
    if (data == MAP_FAILED) {
        perror("Report: mmap failed");
        close(shm_fd);
        sem_close(sem_ready);
        return 1;
    }

    printf("\n================================================================================\n");
    if (data->quantum > 0) {
        printf(" FINAL SHARED-MEMORY REPORT | Algorithm: %s (Quantum = %d)\n", data->algorithm, data->quantum);
    } else {
        printf(" FINAL SHARED-MEMORY REPORT | Algorithm: %s\n", data->algorithm);
    }
    printf("================================================================================\n");
    printf("%-10s %-10s %-10s %-12s %-12s %-10s %-10s\n",
           "Job", "Arrival", "Burst", "Completion", "Turnaround", "Waiting", "Response");
    printf("--------------------------------------------------------------------------------\n");

    for (int i = 0; i < data->num_jobs; i++) {
        Job *j = &data->jobs[i];
        printf("%-10s %-10d %-10d %-12d %-12d %-10d %-10d\n",
               j->id, j->arrival_time, j->burst_time,
               j->completion_time, j->turnaround_time,
               j->waiting_time, j->response_time);
    }

    printf("--------------------------------------------------------------------------------\n");
    printf("%-10s %-10s %-10s %-12s %-12.2f %-10.2f %-10.2f\n",
           "Average", "", "", "",
           data->avg_turnaround, data->avg_waiting, data->avg_response);
    printf("Context Switches: %d | Total Execution Time: %d units\n",
           data->context_switches, data->total_time);
    printf("================================================================================\n\n");

    munmap(data, sizeof(SharedReportData));
    close(shm_fd);
    sem_close(sem_ready);
    return 0;
}