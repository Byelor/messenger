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

  void set_nonblocking(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
}


int main(int argc, char* argv[]) {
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
    int UDPSocket = userUDPSocket();
    set_nonblocking(UDPSocket);
    bind(TCPSocket, (sockaddr*)&self, sizeof(self));
    listen(TCPSocket, 5);

    int kq = kqueue();
    struct kevent change_list[3], event_list[3];
    EV_SET(&change_list[0], TCPSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
    EV_SET(&change_list[1], STDIN_FILENO, EVFILT_READ, EV_ADD, 0, 0, NULL);
    EV_SET(&change_list[2], UDPSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
    kevent(kq, change_list, 3, NULL, 0, NULL);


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

    // Нужно добавить прежде всего отправку широковещательного udp запроса
    // Добавить обработку udp запросов в цикл
    std::string udpMessage = Message(MessageType::SET_NAME, currentUser.serialize()).serialize();
    send(UDPSocket, udpMessage.c_str(), udpMessage.size(), 0);
    while (1) {
        int new_events = kevent(kq, NULL, 0, event_list, 3, NULL);

        for (int i = 0; i < new_events; i++) {

            //Добавить условие получения именно udp запроса
            //получение запроса и данных из него - сохранения в локальный массив сокет-юзер
            //установка tcp соединения по данным, указанным в udp запросе
            
            //Реализовать обработку чужих сообщений в соответствии с типом сообщения
            if (event_list[i].ident == TCPSocket) {
                int n = recv(TCPSocket, buf, sizeof(buf) - 1, 0);
                if (n <= 0) { endwin(); printf("Сервер закрыл соединение\n"); return 0; }
                buf[n] = '\0';
                
                wprintw(chatPad, "%s\n", buf);
                
                autoScroll();
            } 
            else if (event_list[i].ident == STDIN_FILENO) {
                int ch = wgetch(inputWin);

                if (ch == '\n' || ch == KEY_ENTER) {
                    //конкретно для типа сообщения TEXT
                    //Реализовать отправку сообщений всем участникам из вектора участников
                    //оформить всё это в надлежащем виде, то есть сериализировать данные с помощью соответствующих функций

                    if (!currentInput.empty()) {
                        std::string msg = std::string(currentUser.getUsername()) + ": " + currentInput;
                        send(TCPSocket, msg.c_str(), msg.size(), 0);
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
