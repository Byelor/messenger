#include <sys/types.h>
#include <sys/socket.h> 
#include <netinet/in.h> 
#include <iostream> 
#include <unistd.h> 
#include <stdexcept>
#include <arpa/inet.h>
#include "socket_exception.h"
#include <vector>
#include <utility>
#include <unordered_map>
#include <iostream>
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
    char buffer[512];
    while (true)
    {
        memset(&buffer, 0, sizeof(buffer));
        std::cin.getline(buffer, sizeof(buffer));
        send(clientSocket, buffer, sizeof(buffer), 0);
        std::cout << "message was sent!" << std::endl;
    }
}