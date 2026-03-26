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
    void set_nonblocking(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
}
    std::vector<int> sockets;

    void sendAll(int serverSocket, std::vector<int> sockets, char* message, size_t message_size, int except = -1)
    {
        for(const int el: sockets)
        {
            if(except != el)
            {
                send(el, message, message_size, 0);
            }
        }
    }
    int main(int argc, char* argv[])
    {
        int serverSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if(serverSocket < 0)
        {
            throw socket_exception("Socket creation failed!");
        }

        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        addr.sin_family = AF_INET;
        addr.sin_port = htons(8080);

        int bindingResult = bind(serverSocket, (sockaddr*)&addr, sizeof(addr));
        if(bindingResult < 0)
        {
            throw socket_exception("Binding socket failed!");
        }
        int listenResult = listen(serverSocket, 2);
        if(listenResult < 0)
        {
            throw socket_exception("Error in listen result!");
        }

        struct kevent change_event, event_list[32];
        int kq = kqueue();
        EV_SET(&change_event, serverSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
        kevent(kq, &change_event, 1, NULL, 0, NULL);
        while(1){
            int new_events = kevent(kq, NULL, 0, event_list, 32, NULL);

            for (int i = 0; i < new_events; i++) {
                int sock_fd = event_list[i].ident;
                
                if (sock_fd == serverSocket) {
                    // ПРИЕМ НОВОГО СОЕДИНЕНИЯ
                    int client_fd = accept(serverSocket, NULL, NULL);
                    set_nonblocking(client_fd);
                    // Добавляем клиента в kqueue для чтения (EVFILT_READ)
                    EV_SET(&change_event, client_fd, EVFILT_READ, EV_ADD, 0, 0, NULL);
                    kevent(kq, &change_event, 1, NULL, 0, NULL);
                    char buffer[512];
                    int len = sprintf(buffer, "Новый клиент: %d\n", client_fd);

                    sendAll(serverSocket, sockets, buffer, len, client_fd); 

                    
                    sockets.push_back(client_fd);
                    printf(buffer);
                    fflush(stdout);

                } else if (event_list[i].filter == EVFILT_READ) {
                    // ОБРАБОТКА ПРИНЯТЫХ СООБЩЕНИЙ
                    char buf[1024];
                    ssize_t bytes_read = recv(sock_fd, buf, sizeof(buf), 0);
    
                    if (bytes_read <= 0) {
                        char buffer[512];
                        int len = sprintf(buffer, "Клиент %d отключился\n", sock_fd);
                        // Клиент отключился или ошибка
                        printf(buffer);
                        auto it = std::find_if(sockets.begin(), sockets.end(), [sock_fd](int el){return el == sock_fd;});
                        sockets.erase(it);

                        sendAll(serverSocket, sockets, buffer, len, sock_fd); 

                        fflush(stdout);
                        close(sock_fd);
                    } else {
                        char buffer[512];
                        int len = sprintf(buffer, "%.*s", (int)bytes_read, buf);
                        sendAll(serverSocket, sockets, buffer, len, sock_fd); 
                        printf(buffer);
                        fflush(stdout);
                    }
                }
            }
        }
    }
    int createUserSocket();