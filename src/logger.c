#include <stdio.h>
#include <stdlib.h>

int main(void) {
    FILE *log_file = fopen("schedule.log", "a");
    if (!log_file) {
        perror("Logger: failed to open schedule.log");
        return 1;
    }

    char buffer[512];
    while (fgets(buffer, sizeof(buffer), stdin) != NULL) {
        fputs(buffer, log_file);
        fflush(log_file);
    }

    fclose(log_file);
    return 0;
}