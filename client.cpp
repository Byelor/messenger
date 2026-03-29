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
#include <unordered_map>
#include <chrono>
#include <ctime>

#define KEY_ESC 27
struct sockaddr_in self;

uint64_t getCurrentTime()
{
    return std::time(nullptr);
}


UserInfo currentUser;
Dialog history;
Connections online;
bool isHistoryNeeded = true;
bool isConnectedStatusSaved = false;
std::unordered_map<int, std::string> recvBuffers;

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

    auto refreshAll = [&]() {
        prefresh(chatPad, padRow, 0, 0, 0, chatHeight, width - 1);
        werase(inputWin);
        box(inputWin, 0, 0);
        mvwprintw(inputWin, 1, 1, "Message: %s", "");
        wrefresh(inputWin);
    };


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
    int opt = 1;
    // чтобы несколько могли слушать на одном порту
    setsockopt(UDPSocket, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
    
    // бинд
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(7777);
    addr.sin_addr.s_addr = htonl(INADDR_ANY); 
    
    if(bind(UDPSocket, (struct sockaddr*)&addr, sizeof(addr)) < 0)
    {
        throw socket_exception("udp binding error");
    }

    //
    const char* MULTICAST_IP = "239.255.0.1"; // Специальный адрес для локального мультикаста

    // Вступаем в группу мультикаста, чтобы ОС отдавала нам пакеты, присланные на этот адрес
    struct ip_mreq mreq;
    inet_pton(AF_INET, MULTICAST_IP, &mreq.imr_multiaddr.s_addr);
    mreq.imr_interface.s_addr = htonl(INADDR_ANY); 
    if (setsockopt(UDPSocket, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        throw socket_exception("multicast membership error");
    }

    // Явно разрешаем получать мультикаст-пакеты от самих себя
    unsigned char loop = 1;
    setsockopt(UDPSocket, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));
    //

    // kqueue инициализация остается без изменений
    int kq = kqueue();
    struct kevent change_list[64], event_list[64];
    EV_SET(&change_list[0], TCPSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
    EV_SET(&change_list[1], STDIN_FILENO, EVFILT_READ, EV_ADD, 0, 0, NULL);
    EV_SET(&change_list[2], UDPSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
    kevent(kq, change_list, 3, NULL, 0, NULL);

    // Подготовка и отправка первого запроса
    std::string udpMessage = Message(MessageType::SET_NAME, currentUser.serialize()).serialize();

    struct sockaddr_in multicastDestAddr;
    memset(&multicastDestAddr, 0, sizeof(multicastDestAddr));
    multicastDestAddr.sin_family = AF_INET;
    multicastDestAddr.sin_port = htons(7777);
    inet_pton(AF_INET, MULTICAST_IP, &multicastDestAddr.sin_addr.s_addr);

    // Отправляем пакет
    int send_udp_result = sendto(UDPSocket, udpMessage.c_str(), udpMessage.size(), 0, (sockaddr*)&multicastDestAddr, sizeof(multicastDestAddr));

    if(send_udp_result < 0)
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

                        struct sockaddr_in local_addr = self;
                        local_addr.sin_port = 0;              

                        bind(tcp_fd, (sockaddr*)&local_addr, sizeof(local_addr));

                        connect(tcp_fd, (struct sockaddr*)&tcp_addr, sizeof(tcp_addr));

                        std::string myInfo = Message(MessageType::SET_NAME, currentUser.serialize()).serialize();
                        send(tcp_fd, myInfo.data(), myInfo.size(), 0);

                        set_nonblocking(tcp_fd);

                        
                        // теперь делаем non-blocking
                        
                        online.add(UserSession(newUser, tcp_fd));
                        
                        struct kevent evs;
                        EV_SET(&evs, tcp_fd, EVFILT_READ, EV_ADD, 0, 0, NULL);
                        kevent(kq, &evs, 1, NULL, 0, NULL);
                    }
                }
            }
            
            else if (event_list[i].ident == TCPSocket) {
                struct sockaddr_in client_addr;
                socklen_t client_len = sizeof(client_addr);
                int client_fd = accept(TCPSocket, (sockaddr*)&client_addr, &client_len);
                if (client_fd > 0) {
                    set_nonblocking(client_fd);

                    struct kevent ev;
                    EV_SET(&ev, client_fd, EVFILT_READ, EV_ADD, 0, 0, NULL);
                    kevent(kq, &ev, 1, NULL, 0, NULL);

                    //создание сообщения о подключении пользователя
                    Message mess = Message(MessageType::USER_CONNECTED, currentUser.to_string(), getCurrentTime());
                    //добавлять в историю
                    //исправить сохранение истории - должна сохранить под уже существующие элементы и сортироваться по дате
                    std::string packet = mess.serialize();
                    //рассылка на подключенного пользователя
                    /* if(!isConnectedStatusSaved){
                        history.add(mess);
                        isConnectedStatusSaved = true;
                    }*/
                    //таким образом сообщения получит каждый, но с небольшим отклонением по времени
                    send(client_fd, packet.data(), packet.size(), 0);
                    if (isHistoryNeeded) {
                        std::string histReq = Message(MessageType::HISTORY_REQUEST, "").serialize();
                        send(client_fd, histReq.c_str(), histReq.size(), 0);
                        isHistoryNeeded = false;
                    }
                }
     
                autoScroll();
            } 
            else if (event_list[i].ident == STDIN_FILENO) {
                int ch = wgetch(inputWin);
                if (ch == ERR) continue; // нет ввода — пропускаем

                if (ch == '\n' || ch == KEY_ENTER) {
                   
                    if (!currentInput.empty()) {
                        Message message = Message(MessageType::TEXT, currentUser.to_string() + " " + currentInput, getCurrentTime());
                        std::string packet = message.serialize();
                        
                        for (const auto& el : online) {
                            send(el.getSocket(), packet.c_str(), packet.size(), 0);
                        }
                        history.add(message);
                        wprintw(chatPad, "%s\n", message.to_string().c_str());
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
                    std::string packet = Message(MessageType::USER_DISCONNECTED, currentUser.to_string(), getCurrentTime()).serialize();
                    for (const auto& session : online) {
                        int peer_fd = session.getSocket();
                        
                        // 1. Возвращаем сокету блокирующий режим, чтобы recv честно подождал
                        int flags = fcntl(peer_fd, F_GETFL, 0);
                        fcntl(peer_fd, F_SETFL, flags & ~O_NONBLOCK);
                        
                        // 2. Отправляем прощальный пакет
                        send(peer_fd, packet.data(), packet.size(), 0);
                        
                        // 3. Закрываем кран на отправку (шлем наш FIN)
                        shutdown(peer_fd, SHUT_WR);
                        
                        char trash_buf[256];
                        while (recv(peer_fd, trash_buf, sizeof(trash_buf), 0) > 0) {
                        }
                        close(peer_fd);
                    }
                    return 0;
                    //реализовать отправку сообщения о том, что текущий пользователь отключается
                    //должно сперва разослаться всем сообщение с типом 3 - USER_DISCONNECTED
                    //потом для каждого сокета должна быть вызвана функция shutdown();
                    //после чего нужно будет добавить обработчик в месте с READ, чтобы при получении 0 пользователи отключали
                    // этот сокет с помощью close, после чего тот, кто начал отключение тоже должен будет получить 0 байт и запустить close()
                }
            }
            //Реализовать обработку чужих сообщений в соответствии с типом сообщения
            else if (event_list[i].filter == EVFILT_READ) {
                char tmp[4096];
                int n = recv(fd, tmp, sizeof(tmp), 0);
                
                if (n == 0) {
                    online.removeBySocket(fd);
                    recvBuffers.erase(fd);
                    close(fd);
                    continue;
                } else if (n < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
                    online.removeBySocket(fd);
                    recvBuffers.erase(fd);
                    close(fd);
                    continue;
                }
                
                recvBuffers[fd].append(tmp, n);
                
                std::string& buf = recvBuffers[fd];
                while (buf.size() >= sizeof(uint32_t)) {
                    uint32_t netLen;
                    memcpy(&netLen, buf.data(), sizeof(uint32_t));
                    uint32_t msgLen = ntohl(netLen);
                    
                    if (buf.size() < sizeof(uint32_t) + msgLen) break;
                    
                    std::string msgData = buf.substr(0, sizeof(uint32_t) + msgLen);
                    buf.erase(0, sizeof(uint32_t) + msgLen);
                    
                    Message msg;
                    msg.deserialize(msgData);
                    
                    if (msg.getType() == MessageType::SET_NAME) {
                        UserInfo peerInfo;
                        peerInfo.deserialize(msg.getText());
                        UserSession* session = online.getSessionBySocket(fd);
                        if (session) {
                            session->getUserInfo() = peerInfo;
                        } else {
                            online.add(UserSession(peerInfo, fd));
                        }
                    }
                    else if (msg.getType() == MessageType::TEXT) {
                        wprintw(chatPad, "%s\n", msg.to_string().c_str());
                        history.add(msg);
                        autoScroll();
                    }
                    else if (msg.getType() == MessageType::HISTORY_REQUEST) {
                        std::string fullDialog = history.serialize();
                        std::string response = Message(MessageType::HISTORY_RESPONSE, fullDialog).serialize();
                        send(fd, response.data(), response.size(), 0);
                    }
                    else if (msg.getType() == MessageType::HISTORY_RESPONSE) {
                        history.deserialize(msg.getText());
                        for (size_t j = 0; j < history.getCount(); j++) {
                            wprintw(chatPad, "[history] %s\n", history.get(j).to_string().c_str());
                            refreshAll();
                        }
                        autoScroll();
                    }
                    else if(msg.getType() == MessageType::USER_DISCONNECTED)
                    {
                        wprintw(chatPad, "%s\n", msg.to_string().c_str());
                        history.add(msg);
                        autoScroll();
                    }
                    else if(msg.getType() == MessageType::USER_CONNECTED)
                    {
                        wprintw(chatPad, "%s\n", msg.to_string().c_str());
                        history.add(msg);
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
