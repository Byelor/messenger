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
#include <ncurses.h>
#include "structures.h"

#define KEY_ESC 27
struct sockaddr_in self;

UserInfo currentUser;
Dialog history;
Connections online;

  void set_nonblocking(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
}


int main(int argc, char* argv[]) {


    //инициализация интерфейса
    initscr();
    cbreak();
    noecho();

    int height, width;
    getmaxyx(stdscr, height, width);

    
    int padMaxLines = 2000; 
    WINDOW* chatPad = newpad(padMaxLines, width);
    scrollok(chatPad, TRUE);
    keypad(chatPad, TRUE); 


    WINDOW* inputWin = newwin(3, width, height - 3, 0);
    keypad(inputWin, TRUE);
    nodelay(inputWin, TRUE);

    int padRow = 0;
    int chatHeight = height - 4; 

    [&]() {
        prefresh(chatPad, padRow, 0, 0, 0, chatHeight, width - 1);
        werase(inputWin);
        box(inputWin, 0, 0);
        mvwprintw(inputWin, 1, 1, "Message: %s", "");
        wrefresh(inputWin);
    }();


    char buf[1024];
    std::string currentInput;
    auto autoScroll = [&]()
{
    int curY, curX;
    getyx(chatPad, curY, curX);
    if (curY > chatHeight) padRow = curY - chatHeight;
};
    if(argc < 4) {
        std::cerr << "Set the nickname, ip and port!\n./program <nickname> <ip> <port>";
        return 1;
    }
    try{currentUser = UserInfo((std::string)argv[1], (std::string)argv[2], std::stoi(argv[3]));}
    catch (std::exception& e){
        std::cerr << e.what();
        exit(1);
    }
    char userNickName[30];
    strcpy(userNickName, argv[1]);

    memset (&self, 0, sizeof(self));
    inet_pton(AF_INET, currentUser.getIp().c_str(), &self.sin_addr);
    self.sin_family = AF_INET;
    self.sin_port = htons(currentUser.getPort());

    //создание сокета tcp
    auto userTCPSocket = [](){
        int TCPSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if(TCPSocket < 0) throw socket_exception("TCP Socket creation failed!");
        return TCPSocket;
    };

    auto userUDPSocket = [](){
        int UDPSocket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if(UDPSocket < 0) throw socket_exception("UDP Socket creation failed!");
        return UDPSocket;
    };
    int TCPSocket = userTCPSocket();
    set_nonblocking(TCPSocket);
        
    if(bind(TCPSocket, (sockaddr*)&self, sizeof(self)) < 0)
    {
        throw socket_exception("tcp binding error");
    }
    listen(TCPSocket, 5);
    
    int UDPSocket = userUDPSocket();
    if(UDPSocket < 0){
        throw socket_exception("UDP socket failed");
    }

    set_nonblocking(UDPSocket);
    int broadcastEnable = 1;
    int opt = 1;
    setsockopt(UDPSocket, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
    setsockopt(UDPSocket, SOL_SOCKET, SO_BROADCAST, &opt, sizeof(opt));   
     // Настраиваем адрес получателя (Loopback Broadcast)
    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(7777);
    addr.sin_addr.s_addr = INADDR_ANY; 
    if(bind(UDPSocket, (struct sockaddr*)&addr, sizeof(addr)) < 0)
    {
        throw socket_exception("udp binding error");
    }


    int kq = kqueue();
    struct kevent change_list[64], event_list[64];
    EV_SET(&change_list[0], TCPSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
    EV_SET(&change_list[1], STDIN_FILENO, EVFILT_READ, EV_ADD, 0, 0, NULL);
    EV_SET(&change_list[2], UDPSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
    kevent(kq, change_list, 3, NULL, 0, NULL);


    

    // Нужно добавить прежде всего отправку широковещательного udp запроса
    // Добавить обработку udp запросов в цикл
    std::string udpMessage = Message(MessageType::SET_NAME, currentUser.serialize()).serialize();

    struct sockaddr_in broadcastAddr;
    memset(&broadcastAddr, 0, sizeof(broadcastAddr));
    broadcastAddr.sin_family = AF_INET;
    broadcastAddr.sin_port = htons(7777);
    broadcastAddr.sin_addr.s_addr = inet_addr("127.0.0.1");

    int send_udp_result = sendto(UDPSocket, udpMessage.c_str(), udpMessage.size(), 0, (sockaddr*)&broadcastAddr, sizeof(broadcastAddr));

    if(send_udp_result< 0)
    {

        throw socket_exception("send udp error");
    }
    while (1) {
        int new_events = kevent(kq, NULL, 0, event_list, 64, NULL);

        for (int i = 0; i < new_events; i++) {
            int fd = event_list[i].ident;
            //Добавить условие получения именно udp запроса
            //получение запроса и данных из него - сохранения в локальный массив сокет-юзер
            //установка tcp соединения по данным, указанным в udp запросе
            if (fd == UDPSocket) {
                char buff[512]; 
                sockaddr_in peer_addr;
                socklen_t addr_len = sizeof(peer_addr);
                ssize_t n = recvfrom(UDPSocket, buff, sizeof(buff), 0, (sockaddr*)&peer_addr, &addr_len);
                if (n > 0) {
                    Message msg;
                    msg.deserialize(std::string(buff, n));
                    
                    if (msg.getType() == MessageType::SET_NAME) {
                        UserInfo newUser;
                        newUser.deserialize(msg.getText());
                        
                        if (newUser.getUsername() == currentUser.getUsername()) continue;
                        if (online.getSessionByUsername(newUser.getUsername())) continue;
                        
                        int tcp_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                        
                        struct sockaddr_in tcp_addr;
                        memset(&tcp_addr, 0, sizeof(tcp_addr));
                        tcp_addr.sin_family = AF_INET;
                        inet_pton(AF_INET, newUser.getIp().c_str(), &tcp_addr.sin_addr);
                        tcp_addr.sin_port = htons(newUser.getPort());
                        
                        // блокирующий connect
                        connect(tcp_fd, (struct sockaddr*)&tcp_addr, sizeof(tcp_addr));
                        
                        // сразу отправляем GIVE_NAME
                        std::string give = Message(MessageType::GIVE_NAME, "").serialize();
                        send(tcp_fd, give.c_str(), give.size(), 0);
                        
                        // теперь делаем non-blocking
                        set_nonblocking(tcp_fd);
                        
                        online.add(UserSession(newUser, tcp_fd));
                        
                        struct kevent evs;
                        EV_SET(&evs, tcp_fd, EVFILT_READ, EV_ADD, 0, 0, NULL);
                        kevent(kq, &evs, 1, NULL, 0, NULL);
                    }
                }
            }
            /*else if (event_list[i].filter == EVFILT_WRITE) {
                // kqueue вызвал это, когда connect завершился успехом
                int peer_fd = event_list[i].ident;
                
                // Формируем сообщение типа 3 (User Connected) со своими данными
                std::string welcomePacket = Message(static_cast<MessageType>(3), currentUser.serialize()).serialize();
                
                // Отправляем один раз
                send(peer_fd, welcomePacket.data(), welcomePacket.size(), 0);
            }*/
            
            else if (event_list[i].ident == TCPSocket) {
                struct sockaddr_in client_addr;
                socklen_t client_len = sizeof(client_addr);
                int client_fd = accept(TCPSocket, (sockaddr*)&client_addr, &client_len);
                
                if (client_fd > 0) {
                    set_nonblocking(client_fd);
                    
                    struct kevent ev;
                    EV_SET(&ev, client_fd, EVFILT_READ, EV_ADD, 0, 0, NULL);
                    kevent(kq, &ev, 1, NULL, 0, NULL);
                }
                autoScroll();
            } 
            else if (event_list[i].ident == STDIN_FILENO) {
                int ch = wgetch(inputWin);
                if (ch == ERR) continue; // нет ввода — пропускаем

                if (ch == '\n' || ch == KEY_ENTER) {
                    //конкретно для типа сообщения TEXT
                    //Реализовать отправку сообщений всем участникам из вектора участников
                    //оформить всё это в надлежащем виде, то есть сериализировать данные с помощью соответствующих функций

                    if (!currentInput.empty()) {
                        std::string text = currentUser.getUsername() + ": " + currentInput;
                        std::string packet = Message(MessageType::TEXT, text).serialize();
                        
                        for (const auto& el : online) {
                            send(el.getSocket(), packet.c_str(), packet.size(), 0);
                        }
                        
                        wprintw(chatPad, "You: %s\n", currentInput.c_str());
                        autoScroll();
                        currentInput.clear();
                    }
                } 
                else if (ch == 127 || ch == 8 || ch == KEY_BACKSPACE) {
                    if (!currentInput.empty()) currentInput.pop_back();
                } 
                else if (ch == KEY_UP) {
                    if (padRow > 0) padRow--;
                }
                else if (ch == KEY_DOWN) {
                    int curY, curX;
                    getyx(chatPad, curY, curX);
                    if (padRow < curY - chatHeight) padRow++;
                }
                else if (ch >= 32 && ch <= 126) {
                    currentInput += (char)ch;
                }
                else if( ch == KEY_ESC)
                {
                    wprintw(chatPad, "hello", 6);
                    return 0;
                    //реализовать отправку сообщения о том, что текущий пользователь отключается
                    //должно сперва разослаться всем сообщение с типом 3 - USER_DISCONNECTED
                    //потом для каждого сокета должна быть вызвана функция shutdown();
                    //после чего нужно будет добавить обработчик в месте с READ, чтобы при получении 0 пользователи отключали
                    // этот сокет с помощью close, после чего тот, кто начал отключение тоже должен будет получить 0 байт и запустить close()
                }
            }
            //Реализовать обработку чужих сообщений в соответствии с типом сообщения
            else if(event_list[i].filter == EVFILT_READ){
                int n = recv(fd, buf, sizeof(buf) - 1, 0);
                if (n == 0) {
                        // реально закрыли соединение
                        online.removeBySocket(fd);
                        close(fd);
                    } else if (n < 0) {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) continue; // норм, данных просто нет
                        // реальная ошибка
                        online.removeBySocket(fd);
                        close(fd);
                    }else {
                    buf[n] = '\0';
                    Message msg;
                    msg.deserialize(std::string(buf, n));
                    
                    if (msg.getType() == MessageType::USER_CONNECTED) {
                        UserInfo newUser;
                        newUser.deserialize(msg.getText());
                        UserSession* session = online.getSessionBySocket(fd);
                        if (session) session->getUserInfo() = newUser;
                        
                        // отправляем новому пользователю всех кого мы знаем
                        for (const auto& el : online) {
                            if (el.getSocket() == fd) continue; // его самого не отправляем
                            if (el.getUserInfo().getUsername().empty()) continue; // пропускаем заглушки
                            std::string packet = Message(MessageType::SET_NAME, el.getUserInfo().serialize()).serialize();
                            send(fd, packet.data(), packet.size(), 0);
                        }
                    }
                    else if (msg.getType() == MessageType::GIVE_NAME) {
                        int req_socket = event_list[i].ident;
                        
                        // себя отправляем
                        std::string self_packet = Message(MessageType::SET_NAME, currentUser.serialize()).serialize();
                        send(req_socket, self_packet.c_str(), self_packet.size(), 0);
                        
                        // остальных, пропуская самого запросившего и заглушки
                        for(const auto& el: online) {
                            if (el.getSocket() == req_socket) continue; // не отправляем запросившего ему же
                            if (el.getUserInfo().getUsername().empty()) continue;
                            std::string packet = Message(MessageType::SET_NAME, el.getUserInfo().serialize()).serialize();
                            send(req_socket, packet.c_str(), packet.size(), 0);
                        }
                    }
                    else if (msg.getType() == MessageType::SET_NAME) {
                        
                        //добавить всех челиксов
                        UserInfo newUser;
                        newUser.deserialize(msg.getText());
                        
                        if (newUser.getUsername() == currentUser.getUsername()) continue;
                        if (online.getSessionByUsername(newUser.getUsername())) continue;
                        
                        int tcp_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                        set_nonblocking(tcp_fd);
                        
                        struct sockaddr_in tcp_addr;
                        memset(&tcp_addr, 0, sizeof(tcp_addr));
                        tcp_addr.sin_family = AF_INET;
                        inet_pton(AF_INET, newUser.getIp().c_str(), &tcp_addr.sin_addr);
                        tcp_addr.sin_port = htons(newUser.getPort());
                        
                        connect(tcp_fd, (struct sockaddr*)&tcp_addr, sizeof(tcp_addr));
                        online.add(UserSession(newUser, tcp_fd));
                        
                        struct kevent evs;
                        EV_SET(&evs, tcp_fd, EVFILT_READ, EV_ADD, 0, 0, NULL);
                        kevent(kq, &evs, 1, NULL, 0, NULL);
                        
                        //А ТАКЖЕ ОЧЕНЬ ВАЖНО
                        //Отправить запрос на получение всей переписки
                        //реализовать нужно
                    }
                    else if (msg.getType() == MessageType::TEXT) {
                        wprintw(chatPad, "%s\n", msg.getText().c_str());
                        autoScroll();
                    }
                }
            }
        }

        prefresh(chatPad, padRow, 0, 0, 0, chatHeight, width - 1);
        werase(inputWin);
        box(inputWin, 0, 0);
        mvwprintw(inputWin, 1, 1, "Message: %s", currentInput.c_str());
        wrefresh(inputWin);
    }

    endwin();
    return 0;
}
