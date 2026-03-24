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

    void set_nonblocking(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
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
                    printf("Новый клиент: %d\n", client_fd);
                    fflush(stdout);

                } else if (event_list[i].filter == EVFILT_READ) {
                    // ОБРАБОТКА ПРИНЯТЫХ СООБЩЕНИЙ
                    char buf[1024];
                    ssize_t bytes_read = recv(sock_fd, buf, sizeof(buf), 0);

                    if (bytes_read <= 0) {
                        // Клиент отключился или ошибка
                        printf("Клиент %d отключился\n", sock_fd);
                        fflush(stdout);
                        close(sock_fd);
                    } else {
                        // Мы получили данные. В реальном приложении здесь логика обработки.
                        printf("Получено от %d: %.*s\n", sock_fd, (int)bytes_read, buf);
                        fflush(stdout);
                        // ОТПРАВКА СООБЩЕНИЯ (простое эхо)
                        // В kqueue запись можно делать сразу через send(), если данных мало.
                        // Если данных много, нужно регистрировать EVFILT_WRITE.
                        send(sock_fd, "Эхо: ", 6, 0);
                        send(sock_fd, buf, bytes_read, 0);
                    }
                }
            }
        }
    }
    int createUserSocket();