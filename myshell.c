#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <linux/limits.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>
#include "LineParser.h"
#define HISTLEN 10
#define INPUT_SIZE 2048
#define PATH_MAX 4096
#define TERMINATED -1
#define RUNNING 1
#define SUSPENDED 0

typedef struct process
{
    cmdLine *cmd;         /* the parsed command line*/
    pid_t pid;            /* the process id that is running the command*/
    int status;           /* status of the process: RUNNING/SUSPENDED/TERMINATED */
    struct process *next; /* next process in chain */
} process;

process *process_list = NULL;
int debbug = 0;
static char *history[HISTLEN];
static int history_count = 0;
static int history_start = 0;

static void trim_newline(char *str)
{
    if (str == NULL)
        return;
    size_t len = strlen(str);
    if (len > 0 && str[len - 1] == '\n')
    {
        str[len - 1] = '\0';
    }
}

static int is_history_command(const char *cmd)
{
    if (!cmd)
        return 0;
    if ((strcmp(cmd, "history") == 0) ||
        (strcmp(cmd, "!!") == 0) ||
        (cmd[0] == '!' && cmd[1] != '\0'))
        return 1; // !n
    return 0;
}

static void add_to_history(const char *cmd)
{
    if (!cmd || cmd[0] == '\0')
        return;

    if (is_history_command(cmd))
    {
        return; // do not add history commands to history
    }
    char *cmd_copy = strdup(cmd);
    if (history_count < HISTLEN)
    {
        history[(history_start + history_count) % HISTLEN] = cmd_copy;
        history_count++;
    }
    else
    {
        free(history[history_start]);
        history[history_start] = cmd_copy;
        history_start = (history_start + 1) % HISTLEN;
    }
}

static void print_history()
{
    for (int i = 0; i < history_count; i++)
    {
        int index = (history_start + i) % HISTLEN;
        printf("%d: %s\n", i, history[index]);
    }
}

static char *get_history_command(int index)
{
    if (index < 0 || index >= history_count)
    {
        return NULL; // invalid index
    }
    int hist_index = (history_start + index) % HISTLEN;
    return history[hist_index];
}

static char *get_last_history_command()
{
    if (history_count == 0)
    {
        return NULL; // no history
    }
    int last_index = (history_start + history_count - 1) % HISTLEN;
    return history[last_index];
}

static void free_history()
{
    for (int i = 0; i < history_count; i++)
    {
        int index = (history_start + i) % HISTLEN;
        free(history[index]);
    }
    history_count = 0;
    history_start = 0;
}

void updateProcessList(process **process_list)
{
    process *curr = *process_list;
    int status;

    while (curr)
    {
        pid_t result = waitpid(curr->pid, &status, WNOHANG | WUNTRACED | WCONTINUED);
        if (debbug)
            fprintf(stderr, "Debug: waitpid returned %d for pid %d\n", result, curr->pid);
        if (result > 0)
        {
            if (WIFSTOPPED(status))
            {
                curr->status = SUSPENDED;
            }
            else if (WIFCONTINUED(status))
            {
                curr->status = RUNNING;
            }
            else if (WIFEXITED(status) || WIFSIGNALED(status))
            {
                curr->status = TERMINATED;
            }
        }
        // if result == 0 -> process is still running, do nothing
        else if (result < 0)
        {
            // we assume process is terminated if waitpid fails
            curr->status = TERMINATED;
        }
        curr = curr->next;
    }
}

void freeProcessList(process **process_list)
{
    process *current = *process_list;
    process *next;
    while (current != NULL)
    {
        next = current->next;
        freeCmdLines(current->cmd);
        free(current);
        current = next;
    }
    *process_list = NULL;
}

void addProcess(process **process_list, cmdLine *cmd, pid_t pid)
{
    process *new_process = malloc(sizeof(process));
    new_process->cmd = cmd;
    new_process->pid = pid;
    new_process->status = RUNNING;
    new_process->next = *process_list;
    *process_list = new_process;
}

void updateProcessStatus(process *process_list, pid_t pid, int status)
{
    process *p = process_list;
    while (p != NULL)
    {
        if (p->pid == pid)
        {
            p->status = status;
            return;
        }
        p = p->next;
    }
}

void printProcessList(process **process_list)
{
    updateProcessList(process_list);
    process *current = *process_list;
    char *status_str;
    printf("PID\t\tCommand\t\tSTATUS\n");
    while (current != NULL)
    {
        if (current->status == RUNNING)
            status_str = "Running";
        else if (current->status == SUSPENDED)
            status_str = "Suspended";
        else
            status_str = "Terminated";
        printf("%d\t %s\t", current->pid, status_str);
        for (int i = 0; i < current->cmd->argCount; i++)
        {
            printf("%s ", current->cmd->arguments[i]);
        }
        printf("\n");
        if (current->status == TERMINATED)
        {
            // remove from process list
            process *to_delete = current;
            current = current->next;
            // special case: deleting head
            if (to_delete == *process_list)
            {
                *process_list = current;
            }
            else
            {
                process *prev = *process_list;
                while (prev->next != to_delete)
                {
                    prev = prev->next;
                }
                prev->next = current;
            }
            freeCmdLines(to_delete->cmd);
            free(to_delete);
            continue; // skip the current = current->next at the end of the loop
        }
        current = current->next;
    }
}

// handles input and output redirection and executes the command
void execCmd(cmdLine *CmdLine)
{
    if (CmdLine->inputRedirect)
    {
        int fd = open(CmdLine->inputRedirect, O_RDONLY);
        if (fd < 0)
        {
            perror("Input redirection failed");
            exit(1);
        }
        dup2(fd, STDIN_FILENO);
        close(fd);
    }

    // output redirection
    if (CmdLine->outputRedirect)
    {
        int fd = open(CmdLine->outputRedirect,
                      O_WRONLY | O_CREAT | O_TRUNC,
                      0666);
        if (fd < 0)
        {
            perror("Output redirection failed");
            exit(1);
        }
        dup2(fd, STDOUT_FILENO);
        close(fd);
    }

    execvp(CmdLine->arguments[0], CmdLine->arguments);
    perror("execvp failed");
    exit(1);
}

void excutePipeLine(cmdLine *CmdLine)
{
    if (CmdLine->outputRedirect != NULL || CmdLine->next->inputRedirect != NULL)
    {
        fprintf(stderr, "Redirection problems in pipeline\n");
        return;
    }
    int should_wait = CmdLine->blocking;

    cmdLine *left = CmdLine;
    ;
    cmdLine *right = CmdLine->next;

    left->next = NULL;
    right->next = NULL;
    CmdLine->next = NULL;

    int pipefd[2];
    pid_t pId1, pId2;
    if (pipe(pipefd) == -1)
    {
        perror("pipe failed");
        return;
    }
    pId1 = fork();
    if (pId1 == 0) // first child process
    {
        close(STDOUT_FILENO);
        dup(pipefd[1]);
        close(pipefd[1]);
        close(pipefd[0]);
        execCmd(left);
        perror("execvp failed");
        exit(1);
    }
    else if (pId1 < 0)
    {
        // fork failed
        perror("fork failed");
        close(pipefd[0]);
        close(pipefd[1]);
        return;
    }
    else
    {
        close(pipefd[1]);
        addProcess(&process_list, left, pId1);
        pId2 = fork();
        if (pId2 == 0) // second child process
        {
            close(STDIN_FILENO);
            dup(pipefd[0]);
            close(pipefd[0]);
            close(pipefd[1]);
            execCmd(right);
            perror("execvp failed");
            exit(1);
        }
        else if (pId2 < 0)
        {
            // fork failed
            perror("fork failed");
            close(pipefd[0]);
            return;
        }
        else // parent process
        {
            close(pipefd[0]);
            addProcess(&process_list, right, pId2);
            if (should_wait)
            {
                waitpid(pId1, NULL, 0);
                waitpid(pId2, NULL, 0);
            }
        }
    }
}

void excute(cmdLine *CmdLine)
{
    pid_t pId = fork();
    // check if child process
    if (pId == 0)
    {
        if (debbug)
        {
            fprintf(stderr, "PID: %d\n", getpid());
            fprintf(stderr, "Executing command: %s\n", CmdLine->arguments[0]);
        }
        execCmd(CmdLine);
        // if execvp returns, there was an error
        exit(1);
    }
    else if (pId < 0)
    {
        // fork failed
        perror("fork failed");
        exit(1);
    }
    else // pId > 0 for sure - parent process
    {
        // parent process - wait if blocking
        addProcess(&process_list, CmdLine, pId);
        if (CmdLine->blocking)
        {
            waitpid(pId, NULL, 0);
        }
    }
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-d") == 0)
        {
            debbug = 1;
        }
    }

    char line[INPUT_SIZE];
    char cwd[PATH_MAX];
    cmdLine *CmdLine;

    while (1)
    {
        // print current working directory if possible
        if (getcwd(cwd, PATH_MAX) != NULL)
        {
            printf("%s> ", cwd);
        }
        else
        {
            perror("getcwd() error");
            return 1;
        }

        // read input line
        if (fgets(line, INPUT_SIZE, stdin) == NULL)
        {
            freeProcessList(&process_list);
            free_history();
            break;
        }
        trim_newline(line);
        if (strlen(line) == 0)
        {
            continue; // empty line, prompt again
        }

        // handle history commands
        if (strcmp(line, "history") == 0)
        {
            print_history();
            continue;
        }
        else if (strcmp(line, "!!") == 0)
        {
            char *last_cmd = get_last_history_command();
            if (last_cmd == NULL)
            {
                fprintf(stderr, "No commands in history\n");
                continue;
            }
            add_to_history(last_cmd);
            CmdLine = parseCmdLines(last_cmd);
            if (CmdLine == NULL)
            {
                continue; // empty line, prompt again
            }
        }
        else if (line[0] == '!' && strlen(line) > 1)
        {
            char *endptr = NULL;
            long index = strtol(line + 1, &endptr, 10);
            if (endptr == line + 1 || *endptr != '\0')
            {
                fprintf(stderr, "Invalid history command\n");
                continue;
            }
            char *hist_cmd = get_history_command((int)index);
            if (hist_cmd == NULL)
            {
                fprintf(stderr, "No such command in history\n");
                continue;
            }
            add_to_history(hist_cmd);
            CmdLine = parseCmdLines(hist_cmd);
            if (CmdLine == NULL)
            {
                continue; // empty line, prompt again
            }
        }
        else
        {
            add_to_history(line);
            CmdLine = parseCmdLines(line);
            if (CmdLine == NULL)
            {
                continue; // empty line, prompt again
            }
        }
        // if command is "quit", exit shell
        if (strcmp(CmdLine->arguments[0], "quit") == 0)
        {
            freeProcessList(&process_list);
            free_history();
            freeCmdLines(CmdLine);
            break; // no arguments, exit shell
        }

        // if command is "cd", change directory
        if (strcmp(CmdLine->arguments[0], "cd") == 0)
        {
            if (CmdLine->argCount < 2)
            {
                fprintf(stderr, "cd: should get 2 arguments\n");
            }
            else
            {
                // if chdir fails, print error
                if (chdir(CmdLine->arguments[1]) != 0)
                {
                    perror("cd failed");
                }
            }
            freeCmdLines(CmdLine);
            continue;
        }
        // command that sends signals to processes
        if ((strcmp(CmdLine->arguments[0], "zzzz") == 0) ||
            (strcmp(CmdLine->arguments[0], "kuku") == 0) ||
            (strcmp(CmdLine->arguments[0], "blast") == 0) ||
            (strcmp(CmdLine->arguments[0], "procs") == 0))
        {
            if (strcmp(CmdLine->arguments[0], "procs") == 0)
            {
                printProcessList(&process_list);
                freeCmdLines(CmdLine);
                continue;
            }
            if (CmdLine->argCount < 2)
            {
                fprintf(stderr, "%s: should get 2 arguments\n", CmdLine->arguments[0]);
            }
            else
            {
                int sig = 0;
                pid_t pid = atoi(CmdLine->arguments[1]);
                if (strcmp(CmdLine->arguments[0], "zzzz") == 0)
                {
                    sig = SIGSTOP; // go to sleep my little one
                }
                else if (strcmp(CmdLine->arguments[0], "kuku") == 0)
                {
                    sig = SIGCONT; // WAKE UP!!!!!!! (in heavy metal voice)
                }
                else if (strcmp(CmdLine->arguments[0], "blast") == 0)
                {
                    sig = SIGINT; // k*ll yourself
                }
                if (kill(pid, sig) < 0)
                {
                    perror("Signal sending failed");
                }
                else
                {
                    if (sig == SIGSTOP)
                        updateProcessStatus(process_list, pid, SUSPENDED);
                    else if (sig == SIGCONT)
                        updateProcessStatus(process_list, pid, RUNNING);
                    else if (sig == SIGINT)
                        updateProcessStatus(process_list, pid, TERMINATED);
                }
            }
            freeCmdLines(CmdLine);
            continue;
        }

        // execute command if not no pipeline
        if (CmdLine->next == NULL)
        {
            excute(CmdLine);
        }
        else
        {
            excutePipeLine(CmdLine);
        }
    }
}