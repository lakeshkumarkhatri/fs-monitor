#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>

int main(void)
{
    int fd[2];
    pid_t pid;

    char message[] = "File created: example.txt";
    char buffer[256];

    /* Create a pipe */
    if (pipe(fd) == -1) {
        perror("pipe");
        return EXIT_FAILURE;
    }

    /* Create child process */
    pid = fork();

    if (pid == -1) {
        perror("fork");
        close(fd[0]);
        close(fd[1]);
        return EXIT_FAILURE;
    }

    if (pid == 0) {

        /* CHILD PROCESS: Logger */

        close(fd[1]);

        printf("Child process started. PID: %d\n", getpid());

        ssize_t bytes_read = read(fd[0], buffer,
                                  sizeof(buffer) - 1);

        if (bytes_read == -1) {
            perror("read");
            close(fd[0]);
            _exit(EXIT_FAILURE);
        }

        buffer[bytes_read] = '\0';

        printf("Logger received: %s\n", buffer);

        close(fd[0]);

        _exit(EXIT_SUCCESS);
    }

    else {

        /* PARENT PROCESS: Monitor */

        close(fd[0]);

        printf("Parent process started. PID: %d\n", getpid());

        if (write(fd[1], message, strlen(message)) == -1) {
            perror("write");
            close(fd[1]);
            waitpid(pid, NULL, 0);
            return EXIT_FAILURE;
        }

        printf("Parent sent event to logger process.\n");

        close(fd[1]);

        /* Wait for child process */
        int status;

        if (waitpid(pid, &status, 0) == -1) {
            perror("waitpid");
            return EXIT_FAILURE;
        }

        if (WIFEXITED(status)) {
            printf("Child process exited with status: %d\n",
                   WEXITSTATUS(status));
        }
    }

    return EXIT_SUCCESS;
}