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

struct sockaddr_in self;

UserInfo currentUser;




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
        if(TCPSocket < 0) throw socket_exception("Socket creation failed!");
        return TCPSocket;
    };

    int TCPSocket = userTCPSocket();
    
    bind(TCPSocket, (sockaddr*)&self, sizeof(self));
    listen(TCPSocket, 5);

    int kq = kqueue();
    struct kevent change_list[2], event_list[2];
    EV_SET(&change_list[0], TCPSocket, EVFILT_READ, EV_ADD, 0, 0, NULL);
    EV_SET(&change_list[1], STDIN_FILENO, EVFILT_READ, EV_ADD, 0, 0, NULL);
    kevent(kq, change_list, 2, NULL, 0, NULL);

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
    refreshAll();
    char buf[1024];
    std::string currentInput;
    auto autoScroll = [&]()
{
    int curY, curX;
    getyx(chatPad, curY, curX);
    if (curY > chatHeight) padRow = curY - chatHeight;
};
    while (1) {
        int new_events = kevent(kq, NULL, 0, event_list, 2, NULL);

        for (int i = 0; i < new_events; i++) {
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
