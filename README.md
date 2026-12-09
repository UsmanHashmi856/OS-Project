##**Mini CPU Scheduler – Operating Systems Lab Project**##

A multithreaded CPU scheduling simulator developed in C/C++ using POSIX threads, semaphores, mutexes, pipes, processes, and shared memory.

The project implements four CPU scheduling algorithms and demonstrates how an operating system dispatcher manages process execution, synchronization, scheduling decisions, and inter-process communication.

Project Overview

The Mini CPU Scheduler simulates a CPU dispatcher where each job executes as an independent thread. A central dispatcher controls which job receives CPU time using semaphores and synchronization mechanisms.

Unlike a basic scheduling simulator that only calculates scheduling results mathematically, this project demonstrates actual concurrent execution using POSIX threads and process-level communication.

The scheduler supports:

First Come First Served (FCFS)
Shortest Job First (SJF)
Shortest Remaining Time First (SRTF)
Round Robin (RR)

It also includes a separate logger process and a report process that receives scheduling metrics through POSIX shared memory.

Features
1. CPU Scheduling Algorithms
Algorithm	Description	Type
FCFS	Executes jobs in arrival order	Non-preemptive
SJF	Selects the available job with the shortest burst time	Non-preemptive
SRTF	Prioritizes the job with the shortest remaining execution time	Preemptive
Round Robin	Allocates CPU time using a configurable time quantum	Preemptive

The scheduler also supports an all mode to execute and compare all four algorithms using the same input.

2. Multithreaded Execution
Each job runs in its own POSIX thread.
A separate arrival thread introduces jobs into the ready queue according to their arrival times.
A central dispatcher controls CPU allocation.
Job execution is controlled through individual semaphores.
Mutex synchronization protects shared data structures and scheduling state.
3. Process Synchronization

The project demonstrates:

POSIX threads (pthread)
Mutex locks
Unnamed semaphores
Named semaphores
Thread synchronization and coordination
Race condition prevention
Controlled thread execution
4. Inter-Process Communication (IPC)

Logger Process

Created using fork().
Communicates with the scheduler through a pipe.
Uses dup2() to redirect the pipe's read end to standard input.
Records scheduling events in schedule.log.

Report Process

Started using fork() and exec().
Receives final scheduling metrics through POSIX shared memory.
Uses a named semaphore to ensure report data is ready before reading.
Displays the final scheduling report independently of the scheduler process.
5. Scheduling Metrics

The application calculates:

Completion Time
Turnaround Time
Waiting Time
Response Time
Average Waiting Time
Average Turnaround Time
Average Response Time
Context Switches

It also generates a text-based Gantt chart showing the execution sequence of jobs.

Technology Stack
Technology	Purpose
C/C++	Core implementation
GCC / G++	Compilation
POSIX Threads	Concurrent job execution
POSIX Semaphores	Thread and process synchronization
Mutexes	Shared resource protection
fork()	Process creation
exec()	Starting the separate report program
Pipes	Scheduler-to-logger communication
dup2()	Standard input redirection
POSIX Shared Memory	Sharing scheduling metrics
Linux	Target operating system
Makefile	Automated compilation
Project Architecture

The application consists of three main components:

1. Scheduler Process

Reads and validates job input files.
Creates job threads and the arrival thread.
Maintains the ready queue.
Executes the selected scheduling algorithm.
Controls job execution through semaphores.
Calculates scheduling metrics.

2. Logger Process

Runs independently from the scheduler.
Receives scheduling events through a pipe.
Writes events to schedule.log.

3. Report Process

Runs as a separate executable.
Attaches to the scheduler's POSIX shared memory segment.
Waits for the report-ready semaphore.
Displays final scheduling statistics.
Input Format

Jobs are provided through text files.

Each line follows this format:

text
# job_id arrival_time burst_time
P1 0 5
P2 1 3
P3 2 8


The input parser supports:

Multiple jobs (at least 10).
Unsorted arrival times.
Input validation.
Duplicate job ID detection.
Negative value rejection.
Empty or missing input file handling.
Compilation and Execution
Requirements
Linux operating system
GCC or G++ compiler
POSIX threads and semaphore support
Make utility
1. Clone the repository
bash
git clone YOUR_REPOSITORY_URL
cd YOUR_PROJECT_FOLDER

2. Compile the project

Build all required executables using:

bash
make


This generates the scheduler, logger, and report executables.

3. Run scheduling algorithms

Run FCFS:

bash
./scheduler inputs/jobs1.txt fcfs


Run SJF:

bash
./scheduler inputs/jobs1.txt sjf


Run SRTF:

bash
./scheduler inputs/jobs1.txt srtf


Run Round Robin with quantum 2:

bash
./scheduler inputs/jobs1.txt rr 2

4. Compare all algorithms
bash
./scheduler inputs/jobs1.txt all 2


This executes all scheduling algorithms and displays a comparison of their performance.

5. Clean generated files
bash
make clean

Output and Results

The scheduler generates:

Text-based Gantt charts.
Per-job scheduling statistics.
Average scheduling metrics.
Context switch counts.
Algorithm comparison tables.
schedule.log containing scheduling events.
A separate final report through the report process.
Synchronization and IPC Design
Mechanism	Implementation
state_mutex	Protects the ready queue, simulation clock, job states, and shared counters
run_sem[i]	Controls when an individual job thread can execute
done_sem	Coordinates job completion and arrival-thread synchronization
tick_sem	Coordinates arrival processing with simulation time
SEM_REPORT_READY	Synchronizes report-process access to shared metrics
Pipe	Transfers events from scheduler to logger
POSIX Shared Memory	Transfers final metrics to the report process

All semaphores are initialized according to their synchronization requirements. Per-job execution and report-ready semaphores begin at zero.

Testing

The project includes multiple input scenarios to evaluate scheduling behaviour:

All jobs arriving at time zero.
Jobs arriving at different times with idle CPU intervals.
Jobs with different arrival and burst times to demonstrate differences between scheduling algorithms.

Testing covers:

Scheduling algorithm correctness.
Input validation.
Thread synchronization.
Semaphore coordination.
Ready queue management.
Context switch calculation.
Gantt chart generation.
Logger process communication.
Shared memory report generation.
Scheduling Conventions
One simulated time unit equals 150 milliseconds.
Ties are resolved by earliest arrival time, followed by lexicographically smaller job ID.
Round Robin places newly arriving jobs in the ready queue before the preempted job when both events occur at the same time.
Context switches count transitions between different jobs.
Initial dispatch and transitions to or from IDLE are excluded from context switch counts.
Learning Objectives

This project demonstrates practical operating system concepts, including:

CPU scheduling and dispatching.
Process and thread management.
Preemptive and non-preemptive scheduling.
Race condition prevention.
Critical section protection.
Semaphore-based synchronization.
Inter-process communication.
Process creation and execution.
Shared memory management.
Resource cleanup and process lifecycle management.
Group Members and Contributions
Member	Roll Number	Contributions
Afzal Khan	24I-2117	Job parsing, scheduling algorithms, multithreaded execution, dispatcher, mutexes and semaphores
Usman Hashmi	24K-2014	Gantt charts, scheduling metrics, algorithm comparison, logger process, pipes, shared memory and report process
Project Information
Course: Operating Systems Lab
Project: Mini CPU Scheduler
Platform: Linux
Language: C/C++
Scheduling Algorithms: FCFS, SJF, SRTF, Round Robin
Core Concepts: Threads, Semaphores, Mutexes, Pipes, Processes and Shared Memory

Developed as part of the Operating Systems Lab coursework.
