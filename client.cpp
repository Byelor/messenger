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
    // server configuration
      memset (&server, 0, sizeof(server));
        inet_pton(AF_INET, "127.0.0.1", &server.sin_addr);
        server.sin_family = AF_INET;
        server.sin_port = htons(8080);
    //

    int clientSocket = userSocket();
    int connectionResult = connect(clientSocket, (sockaddr*)&server, sizeof(server));
    //добавить буфер, который примет сообщение от сервера, чтобы программа не заканчивалась на rst
    int kq = kqueue();
    struct kevent change_list[2], event_list[2];

    // 1. Следим за данными из сокета
    EV_SET(&change_list[0], clientSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
    // 2. Следим за вводом из стандартного ввода (клавиатура)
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
                printf("\n[Сообщение]: %s", buf);
                fflush(stdout);
            } 
            else if (event_list[i].ident == STDIN_FILENO) {
                // ПОЛЬЗОВАТЕЛЬ ВВЕЛ ТЕКСТ
                fgets(buf, sizeof(buf), stdin);
                send(clientSocket, buf, strlen(buf), 0);
                printf("Вы отправили: %s", buf);
            }
        }
    }
}