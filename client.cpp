#include <sys/types.h>
    #include <sys/socket.h> 
    #include <netinet/in.h> 
    #include <iostream> 
    #include <unistd.h> 
    #include <stdexcept>
    #include <arpa/inet.h>
    #include "socket_exception.h"
    #include <sys/event.h>
    #include <sys/time.h>
    #include <fcntl.h>
    #include <vector>
struct sockaddr_in server;

int userSocket(){
    int clientSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if(clientSocket < 0)
        {
            throw socket_exception("Socket creation failed!");
        }
        return clientSocket;
}


int main(int argc, char* argv[])
{
    if(argc < 2)
    {
        std::cerr << "Set the nickname!";
        return 1;
    }
    char userNickName[30];
    strcpy(userNickName, argv[1]);
    // server configuration
      memset (&server, 0, sizeof(server));
        inet_pton(AF_INET, "127.0.0.1", &server.sin_addr);
        server.sin_family = AF_INET;
        server.sin_port = htons(8080);
    //

    int clientSocket = userSocket();
    int connectionResult = connect(clientSocket, (sockaddr*)&server, sizeof(server));
    int kq = kqueue();
    struct kevent change_list[2], event_list[2];

    EV_SET(&change_list[0], clientSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
    EV_SET(&change_list[1], STDIN_FILENO, EVFILT_READ, EV_ADD, 0, 0, NULL);
    
    kevent(kq, change_list, 2, NULL, 0, NULL);

    char buf[1024];
    while (1) {
        int new_events = kevent(kq, NULL, 0, event_list, 2, NULL);

        for (int i = 0; i < new_events; i++) {
            if (event_list[i].ident == clientSocket) {
                // ПРИШЛО СООБЩЕНИЕ ОТ СЕРВЕРА
                int n = recv(clientSocket, buf, sizeof(buf) - 1, 0);
                if (n <= 0) { printf("Сервер закрыл соединение\n"); return 0; }
                buf[n] = '\0';
                printf("\n\t%s", buf);
                fflush(stdout);
            } 
            else if (event_list[i].ident == STDIN_FILENO) {
                // ПОЛЬЗОВАТЕЛЬ ВВЕЛ ТЕКСТ
                fgets(buf, sizeof(buf), stdin);
                char message[512];
                int messLength = sprintf(message, "%s: %s",userNickName, buf);       
                send(clientSocket, message, messLength, 0);
            }
        }
    }
}