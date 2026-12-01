#ifndef MESSAGE_H
#define MESSAGE_H

void handle_message(FILE *rsp, char *message);
void message_request_execute(void *context);
void message_request_reject(void *context);
bool message_loop_begin(char *socket_path);

#endif
