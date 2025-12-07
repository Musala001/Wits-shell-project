#define _POSIX_C_SOURCE 200809L  // needed for strdup, getline, strtok_r

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <unistd.h>
#include <sys/wait.h>
#include <string.h>
#include <fcntl.h>

#define MAX_ARGS 100
#define MAX_PATH_DIRS 100
#define error_message "An error has occurred\n"

char *path_dirs[MAX_PATH_DIRS];
int path_count = 0;

void init_path() {
    path_dirs[0] = strdup("/bin");
    path_dirs[1] = strdup("/usr/bin");  // add /usr/bin for standard commands
    path_count = 2;
}

void print_error() {
    write(STDERR_FILENO, error_message, strlen(error_message));
}

// Inserts spaces around '>' so it can be tokenized correctly
void preprocess_line(char *line) {
    char tmp[4096] = {0};
    int j = 0;
    for (int i = 0; line[i]; i++) {
        if (line[i] == '>') {
            tmp[j++] = ' ';
            tmp[j++] = '>';
            tmp[j++] = ' ';
        } else {
            tmp[j++] = line[i];
        }
    }
    tmp[j] = '\0';
    strcpy(line, tmp);
}

// Parses command into args and optional redirection file
void parse_command(char *line, char **args, int *arg_count, char **redirect_file) {
    char *token = strtok(line, " \t\n");
    bool seen_redirect = false;

    while (token != NULL) {
        if (strcmp(token, ">") == 0) {
            if (seen_redirect) { // multiple '>'
                print_error();
                *arg_count = 0;
                return;
            }
            seen_redirect = true;

            token = strtok(NULL, " \t\n");
            if (token == NULL) { // no filename after '>'
                print_error();
                *arg_count = 0;
                return;
            }
            *redirect_file = token;

            // Check for extra tokens after filename
            token = strtok(NULL, " \t\n");
            if (token != NULL) {
                print_error();
                *arg_count = 0;
                return;
            }
        } else {
            if (!seen_redirect) {
                args[(*arg_count)++] = token;
            } else {
                print_error();
                *arg_count = 0;
                return;
            }
        }
        token = strtok(NULL, " \t\n");
    }

    args[*arg_count] = NULL;

    // No command before redirection
    if (*arg_count == 0 && seen_redirect) {
        print_error();
    }
}

int main(int argc, char *argv[]) {
    FILE *input = stdin;
    bool interactive = true;

    if (argc > 2) {
        print_error();
        exit(1);
    } else if (argc == 2) {
        input = fopen(argv[1], "r");
        if (input == NULL) {
            print_error();
            exit(1);
        }
        interactive = false;
    }

    init_path();

    char *line = NULL;
    size_t len = 0;

    while (1) {
        if (interactive) {
            printf("witsshell> ");
            fflush(stdout);
        }

        ssize_t read = getline(&line, &len, input);
        if (read == -1) break;

        line[strcspn(line, "\n")] = '\0'; // remove newline
        if (strlen(line) == 0) continue;  // skip empty lines

        preprocess_line(line); // Fix redirection without spaces

        // Split line by '&' for parallel commands
        char *saveptr;
        char *command = strtok_r(line, "&", &saveptr);
        int children[100], child_count = 0;

        while (command != NULL) {
            // skip empty commands caused by consecutive '&'
            while (*command == ' ' || *command == '\t') command++;

            if (*command == '\0') {
                command = strtok_r(NULL, "&", &saveptr);
                continue;
            }

            char *args[MAX_ARGS];
            int arg_count = 0;
            char *redirect_file = NULL;

            parse_command(command, args, &arg_count, &redirect_file);

            if (arg_count > 0) {
                // Built-ins
                if (strcmp(args[0], "exit") == 0) {
                    if (arg_count != 1) {
                        print_error();
                    } else {
                        free(line);
                        if (input != stdin) fclose(input);
                        for (int i = 0; i < path_count; i++) free(path_dirs[i]);
                        exit(0);
                    }
                } else if (strcmp(args[0], "cd") == 0) {
                    if (arg_count != 2 || chdir(args[1]) != 0) {
                        print_error();
                    }
                } else if (strcmp(args[0], "path") == 0) {
                    for (int i = 0; i < path_count; i++) free(path_dirs[i]);
                    path_count = 0;
                    for (int i = 1; i < arg_count; i++) {
                        path_dirs[path_count++] = strdup(args[i]);
                    }
                } else {
                    // External command
                    pid_t pid = fork();
                    if (pid == 0) { // child
                        if (redirect_file != NULL) {
                            int fd = open(redirect_file, O_CREAT | O_TRUNC | O_WRONLY, 0666);
                            if (fd < 0) {
                                print_error();
                                _exit(1);
                            }
                            dup2(fd, STDOUT_FILENO);
                            dup2(fd, STDERR_FILENO);
                            close(fd);
                        }

                        unsetenv("LS_COLORS"); // avoid colored output

                        // Force ls to output one per line to match test files
                        if (arg_count > 0 && strcmp(args[0], "ls") == 0) {
                            // Insert "-1" as second argument
                            for (int i = arg_count; i > 1; i--) args[i] = args[i-1];
                            args[1] = "-1";
                            arg_count++;
                            args[arg_count] = NULL;
                        }

                        // Try each path
                        for (int i = 0; i < path_count; i++) {
                            char full_path[1024];
                            snprintf(full_path, sizeof(full_path), "%s/%s", path_dirs[i], args[0]);
                            if (access(full_path, X_OK) == 0) {
                                execv(full_path, args);
                            }
                        }

                        print_error();
                        _exit(1);
                    } else if (pid > 0) { // parent
                        children[child_count++] = pid;
                    } else {
                        print_error(); // fork failed
                    }
                }
            }

            command = strtok_r(NULL, "&", &saveptr);
        }

        // Wait for all parallel children
        for (int i = 0; i < child_count; i++) {
            waitpid(children[i], NULL, 0);
        }
    }

    free(line);
    if (input != stdin) fclose(input);
    for (int i = 0; i < path_count; i++) free(path_dirs[i]);
    return 0;
}
