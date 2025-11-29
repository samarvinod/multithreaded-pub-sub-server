/* shell.c
 * Demonstration of multiplexing I/O with a background thread also printing.
 **/

 #include "smq/thread.h"
 #include "smq/client.h"
 
 #include <ctype.h>
 #include <stdbool.h>
 #include <stdio.h>
 #include <stdlib.h>
 #include <string.h>
 #include <termios.h>
 #include <unistd.h>
 
 /* Constants */
 #define BACKSPACE 127
 #define NAME_SIZE 64
 #define HOST_SIZE 128
 #define PORT_SIZE 16
 #define TOPIC "chat"
 
 /* Functions
  * https://viewsourcecode.org/snaptoken/kilo/02.enteringRawMode.html
  */
 
 void toggle_raw_mode() {
     static struct termios OriginalTermios = {0};
     static bool enabled = false;
 
     if (enabled) {
         tcsetattr(STDIN_FILENO, TCSAFLUSH, &OriginalTermios);
     } else {
         tcgetattr(STDIN_FILENO, &OriginalTermios);
         atexit(toggle_raw_mode);
 
         struct termios raw = OriginalTermios;
         raw.c_lflag &= ~(ECHO | ICANON | IEXTEN);
         raw.c_cc[VMIN] = 0;
         raw.c_cc[VTIME] = 1;
 
         tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
         enabled = true;
     }
 }
 
 /* Threads */
 void *background_thread(void *arg) {
     SMQ *smq = (SMQ *)arg;
 
     while (smq_running(smq)) {
         char *message = smq_retrieve(smq);
         if (message) {
             printf("\r\n>>> %s\n> ", message);
             fflush(stdout);
             free(message);
         } else {
             usleep(100000); // avoid busy waiting
         }
     }
 
     return NULL;
 }
 
 /* Main Execution */
 
 int main(int argc, char *argv[]) {
     char name[NAME_SIZE];
     char host[HOST_SIZE];
     char port[PORT_SIZE];
 
     printf("Welcome to Cam & Samar's Chat!\n");
     printf("Type /exit or /quit to leave.\n");
     printf("---\n");
 
     printf("Enter your Username: ");
     fflush(stdout);
     fgets(name, NAME_SIZE, stdin);
     name[strcspn(name, "\n")] = 0;
 
     printf("Enter server Host (e.g., student11.cse.nd.edu): ");
     fflush(stdout);
     fgets(host, HOST_SIZE, stdin);
     host[strcspn(host, "\n")] = 0;
 
     printf("Enter server Port (e.g., 9456): ");
     fflush(stdout);
     fgets(port, PORT_SIZE, stdin);
     port[strcspn(port, "\n")] = 0;
 
     /* Create SMQ connection */
     SMQ *smq = smq_create(name, host, port);
     if (!smq) {
         fprintf(stderr, "Failed to connect to %s:%s\n", host, port);
         return 1;
     }
 
     smq_subscribe(smq, TOPIC);
     printf("Connected to topic '%s' as '%s'\n---\n> ", TOPIC, name);
     fflush(stdout);
 
     toggle_raw_mode();
 
     Thread incoming;
     thread_create(&incoming, NULL, background_thread, smq);
 
     /* Foreground Thread */
     char input_buffer[BUFSIZ] = "";
     size_t input_index = 0;
 
     while (true) {
         char input_char = 0;
         read(STDIN_FILENO, &input_char, 1);
 
         if (input_char == '\n') { // Process command
             input_buffer[input_index] = '\0';
 
             if (strcmp(input_buffer, "/quit") == 0 || strcmp(input_buffer, "/exit") == 0) {
                 break;
             } else if (input_index > 0) {
                 char msg[BUFSIZ];
                 snprintf(msg, sizeof(msg), "%s: %s", name, input_buffer);
                 smq_publish(smq, TOPIC, msg);
             }
 
             input_index = 0;
             input_buffer[0] = 0;
             printf("\r\n> ");
             fflush(stdout);
         } else if (input_char == BACKSPACE && input_index) {
             input_buffer[--input_index] = 0;
         } else if (!iscntrl(input_char) && input_index < BUFSIZ - 1) {
             input_buffer[input_index++] = input_char;
             input_buffer[input_index] = 0;
         }
 
         printf("\r> %s", input_buffer);
         fflush(stdout);
     }
 
     // Cleanup
     smq_shutdown(smq);
     thread_join(incoming, NULL);
     smq_delete(smq);
 
     printf("\nThanks for chatting, %s! Goodbye!\n", name);
     return 0;
 }