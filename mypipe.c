#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

#define BUF_SIZE 4096

int main(int argc, char **argv) {
    if (argc < 2) {// check for message argument
        fprintf(stderr, "Usage: %s \"message\"\n", argv[0]);
        return 1;
    }

    int pipefd[2];  // pipefd[0] = read end, pipefd[1] = write end

    // check if pipe creation succeeded
    if (pipe(pipefd) == -1) {
        perror("pipe failed");
        return 1;
    }

    pid_t pid = fork();// create a new process
    if (pid < 0) {
        perror("fork failed");
        return 1;
    }

    // child process
    if (pid == 0) {
        // closing unused read end
        close(pipefd[0]);
        const char *msg = argv[1];
        ssize_t len = strlen(msg);

        // write message to pipe
        if (write(pipefd[1], msg, len) < 0) {
            // handle write error
            perror("write failed");
            close(pipefd[1]);
            _exit(1);
        }

        close(pipefd[1]);  // close write end to signal EOF to parent
        _exit(0);
    } 
    // parent process
    else {
        close(pipefd[1]);  // parent does not write, close write end

        char buffer[BUF_SIZE];
        // read message from pipe
        ssize_t nread = read(pipefd[0], buffer, BUF_SIZE - 1);
        if (nread < 0) {
            perror("read failed");
            close(pipefd[0]);
            return 1;
        }

        buffer[nread] = '\0'; // null-terminate the string
        printf("%s\n", buffer);
        // close read end
        close(pipefd[0]);
        waitpid(pid, NULL, 0); // wait for child to finish if needed
        return 0;
    }
}
