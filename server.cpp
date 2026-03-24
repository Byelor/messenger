    #include <sys/types.h>
    #include <sys/socket.h> 
    #include <netinet/in.h> 
    #include <iostream> 
    #include <unistd.h> 
    #include <stdexcept>
    #include <arpa/inet.h>
    #include "socket_exception.h"
    #include "all.h"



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



        struct sockaddr_in client;
        socklen_t client_size = sizeof(client);
        memset (&client, 0, sizeof(client));
        int acceptResult = accept(serverSocket, (sockaddr*)&client, &client_size);
        if(acceptResult < 0)
        {
            throw socket_exception("error accept!");
        }
        User user1 = User();
        User user2 = User();
        Message mess = Message();
        char buffer[512];
        recv(acceptResult, &buffer, sizeof(buffer), 0);
        networkRR::readRequest(buffer, user1, user2, mess);
        std::cout << user1.getName() << std::endl;
        std::cout << user2.getName() << std::endl;
        std::cout << mess.getMessage();
    }
    int createUserSocket();