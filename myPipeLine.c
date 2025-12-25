#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

int debug = 0;

int main(int argc, char **argv){
    // check for debug flag
    if (argc > 1 && strcmp(argv[1], "-d") == 0){
        debug = 1;
    }

    int pipefd[2];  // pipefd[0] = read end, pipefd[1] = write end

    if (debug) fprintf(stderr, "(parent_process>forking…)\n");
    pipe(pipefd); // create the pipe
    pid_t pid1 = fork();// create a new process
    if (pid1 < 0) {
        perror("first fork failed");
        return 1;
    }
    // child process
    if (pid1 == 0) {
        close(STDOUT_FILENO); // close standard output
        if (debug) fprintf(stderr, "(child1>redirecting stdout to the write end of the pipe…)\n");
        dup(pipefd[1]); // duplicate write end of pipe to standard output
        close(pipefd[1]); // close write end of pipe
        if (debug) fprintf(stderr, "(child1>going to execute cmd: ls -lsa)\n");
        execlp("ls", "ls", "-lsa", NULL); // execute "ls -lsa" command
    }
    // parent process
    else {
        if (debug) fprintf(stderr, "parent_process>created process with id: %d\n", pid1);
        if (debug) fprintf(stderr, "(parent_process>closing the write end of the pipe…)\n");
        close(pipefd[1]); // close write end of pipe
        pid_t pid2 = fork(); // create another process
        if (pid2 < 0) {
            perror("second fork failed");
            return 1;
        }
        // second child process
        if (pid2 == 0) {
            close(STDIN_FILENO); // close standard input
            if (debug) fprintf(stderr, "(child2>redirecting stdin to the read end of the pipe…)\n");
            dup(pipefd[0]); // duplicate read end of pipe to standard input
            close(pipefd[0]); // close read end of pipe
            if (debug) fprintf(stderr, "(child2>going to execute cmd: tail -n 3)\n");
            execlp("tail", "tail", "-n", "3", NULL); // execute "tail -n 3" command
        }
        else{
            if (debug) fprintf(stderr, "(parent_process>closing the read end of the pipe…)\n");
            close(pipefd[0]); // close read end of pipe in parent
            if (debug) fprintf(stderr, "(parent_process>waiting for child processes to terminate…)\n");
            waitpid(pid1, NULL, 0); // wait for first child to finish
            waitpid(pid2, NULL, 0); // wait for second child to finish
        }
    }
}