#pragma once
#include <string>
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
#include <chrono>
#include <algorithm>


class Serializable {
public:
    virtual ~Serializable() {}
    virtual std::string serialize() const = 0;
    virtual void deserialize(const std::string& data) = 0;
};

class UserInfo : public Serializable {
private:
    std::string username;
    std::string ip;
    int port;

public:
    UserInfo() : username(""), ip(""), port(0) {}
    UserInfo(std::string n, std::string i, int p) : username(n), ip(i), port(p) {}

    std::string getUsername() const { return username; }
    std::string getIp() const { return ip; }
    int getPort() const { return port; }

    void setUsername(const std::string& n) { username = n; }
    void setIp(const std::string& i) { ip = i; }
    void setPort(int p) { port = p; }


    std::string serialize() const {
        std::string packet;
        // Длина ника (1 байт)
        uint8_t nameLen = static_cast<uint8_t>(username.size());
        packet.push_back(reinterpret_cast<char&>(nameLen));
        // Сам ник
        packet.append(username);
        // IP (4 байта)
        struct in_addr addr;
        inet_pton(AF_INET, ip.c_str(), &addr);
        uint32_t netIp = addr.s_addr; // уже в сетевом порядке
        packet.append(reinterpret_cast<char*>(&netIp), sizeof(netIp));
        // 4. Порт (2 байта)
        uint16_t netPort = htons(static_cast<uint16_t>(port));
        packet.append(reinterpret_cast<char*>(&netPort), sizeof(netPort));
        return packet;
    }

    void deserialize(const std::string& packet) {
        if (packet.empty()) return;
        size_t offset = 0;
        // Длина ника
        uint8_t nameLen = static_cast<uint8_t>(packet[offset]);
        offset += 1;
        // Ник
        username = packet.substr(offset, nameLen);
        offset += nameLen;
        // IP
        uint32_t netIp;
        memcpy(&netIp, &packet[offset], sizeof(netIp));
        offset += sizeof(netIp);
        struct in_addr addr;
        addr.s_addr = netIp;
        char ip_str[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &addr, ip_str, INET_ADDRSTRLEN);
        ip = ip_str;
        // 4. Порт
        uint16_t netPort;
        memcpy(&netPort, &packet[offset], sizeof(netPort));
        port = ntohs(netPort);
    }
    std::string to_string() const {
        if (username.empty() && ip.empty()) {
            return "Unknown User";
        }
        
        return username + " [" + ip + ":" + std::to_string(port) + "]";
    }
};


enum class MessageType : uint8_t {
    TEXT = 1,
    SET_NAME = 2,
    
    USER_CONNECTED = 3,
    USER_DISCONNECTED = 4,
    HISTORY_REQUEST = 5,
    HISTORY_RESPONSE = 6,
    GIVE_NAME = 7,
};

class Message : public Serializable {
private:
    MessageType type;
    uint64_t timestamp; 
    std::string text;

public:
    Message() : type(MessageType::TEXT), timestamp(0), text("") {}
    
    Message(MessageType t, std::string txt, uint64_t ts = 0) 
        : type(t), timestamp(ts), text(std::move(txt)) {}

    MessageType getType() const { return type; }
    void setType(MessageType t) { type = t; }

    uint64_t getTimestamp() const { return timestamp; }
    void setTimestamp(uint64_t ts) { timestamp = ts; }

    std::string getText() const { return text; }
    void setText(const std::string& t) { text = t; }

    std::string serialize() const override {
        std::string inner;
        
        //Тип (1 байт)
        uint8_t t = static_cast<uint8_t>(type);
        inner.push_back(static_cast<char>(t));

        //ВРЕМЯ (8 байт, приводим к сетевому порядку байт)
        uint64_t netTs = htonll(timestamp); 
        inner.append(reinterpret_cast<const char*>(&netTs), sizeof(netTs));
        
        //Длина текста (4 байта)
        uint32_t len = htonl(static_cast<uint32_t>(text.size()));
        inner.append(reinterpret_cast<const char*>(&len), sizeof(len));
        
        //Текст
        inner.append(text);

        //Внешний prefix (длина всего пакета)
        std::string packet;
        uint32_t totalLen = htonl(static_cast<uint32_t>(inner.size()));
        packet.append(reinterpret_cast<const char*>(&totalLen), sizeof(totalLen));
        packet.append(inner);
        
        return packet;
    }

    void deserialize(const std::string& packet) override {
        size_t offset = sizeof(uint32_t); 
        
        // Проверка на минимальный размер пакета: 
        // 1 байт (тип) + 8 байт (время) + 4 байта (длина текста) = 13 байт
        if (packet.size() < offset + 1 + sizeof(uint64_t) + sizeof(uint32_t)) return;

        // 1. Тип
        type = static_cast<MessageType>(packet[offset]);
        offset += 1;

        // 2. ВРЕМЯ
        uint64_t netTs;
        std::memcpy(&netTs, &packet[offset], sizeof(uint64_t));
        timestamp = ntohll(netTs); 
        offset += sizeof(uint64_t);

        // 3. Длина текста
        uint32_t netLen;
        std::memcpy(&netLen, &packet[offset], sizeof(uint32_t));
        uint32_t hostLen = ntohl(netLen);
        offset += sizeof(uint32_t);

        // 4. Текст
        if (packet.size() >= offset + hostLen) {
            text = packet.substr(offset, hostLen);
        }
    }

    std::string to_string() const {
        std::string timeStr = "--.--.---- --:--:--";
        if (timestamp != 0) {
            std::time_t rawtime = static_cast<std::time_t>(timestamp);
            struct tm * timeinfo = std::localtime(&rawtime);
            char buffer[30];
            std::strftime(buffer, sizeof(buffer), "%d.%m.%Y %H:%M:%S", timeinfo);
            timeStr = buffer;
        }

        if (type == MessageType::TEXT) {
            return "[" + timeStr + "] " + text;
        } 
        else if (type == MessageType::USER_DISCONNECTED) {
            return "[" + timeStr + "] [System]: User " + text + " disconnected";
        }
        else if (type == MessageType::USER_CONNECTED) {
            return "[" + timeStr + "] [System]: User " + text + " connected";
        }

        return "[" + timeStr + "] [Type: " + std::to_string(static_cast<int>(type)) + "] " + text;
    }
};


template <typename T>
class Storage {
protected:
    std::vector<T> items; 

public:
    Storage() = default;
    virtual ~Storage() = default;

    void add(const T& item) {
        items.push_back(item);
    }

    T& get(size_t index) {
        return items.at(index); 
    }

    const T& get(size_t index) const {
        return items.at(index);
    }

    size_t getCount() const {
        return items.size();
    }

    void clear() {
        items.clear();
    }
    
    auto begin() { return items.begin(); }
    auto end() { return items.end(); }
    auto begin() const { return items.begin(); }
    auto end() const { return items.end(); }
};

class Dialog : public Storage<Message>, public Serializable {
public:
    std::string serialize() const override {
        std::string packet;
        
        uint32_t c = htonl(static_cast<uint32_t>(items.size()));
        packet.append(reinterpret_cast<const char*>(&c), sizeof(c));
        
        for (const auto& msg : items) {
            std::string msgData = msg.serialize();
            uint32_t msgSize = htonl(static_cast<uint32_t>(msgData.size()));
            
            packet.append(reinterpret_cast<const char*>(&msgSize), sizeof(msgSize));
            packet.append(msgData);
        }
        
        return packet;
    }

    void deserialize(const std::string& data) override {
        if (data.size() < sizeof(uint32_t)) return;

        size_t offset = 0;
        
        uint32_t netCount;
        std::memcpy(&netCount, &data[offset], sizeof(uint32_t));
        int hostCount = ntohl(netCount);
        offset += sizeof(uint32_t);

        items.reserve(hostCount + items.size());

        for (int i = 0; i < hostCount; ++i) {
            // Защита от выхода за пределы строки
            if (offset + sizeof(uint32_t) > data.size()) break;

            uint32_t netMsgSize;
            std::memcpy(&netMsgSize, &data[offset], sizeof(uint32_t));
            uint32_t msgSize = ntohl(netMsgSize);
            offset += sizeof(uint32_t);

            if (offset + msgSize > data.size()) break;

            std::string msgData = data.substr(offset, msgSize);
            offset += msgSize;

            Message msg;
            msg.deserialize(msgData);
            add(msg); 
        }
        sort(items.begin(), items.end(), [](const Message& a, const Message& b){return a.getTimestamp() < b.getTimestamp();});
    }
};

class UserSession {
private:
    UserInfo user;
    int socketFd;

public:
    UserSession() : socketFd(-1) {}
    UserSession(const UserInfo& u, int sock) : user(u), socketFd(sock) {}

    UserInfo& getUserInfo() { return user; }
    const UserInfo& getUserInfo() const { return user; }
    
    int getSocket() const { return socketFd; }
    void setSocket(int fd) { socketFd = fd; }

    bool sendPacket(const std::string& data) const {
        if (socketFd < 0) return false;
        return send(socketFd, data.c_str(), data.size(), 0) > 0;
    }
};

class Connections : public Storage<UserSession> {
public:
    UserSession* getSessionBySocket(int fd) {
        for (auto& s : items) {
            if (s.getSocket() == fd) return &s;
        }
        return nullptr;
    }

    void removeBySocket(int fd) {
        for (auto it = items.begin(); it != items.end(); ++it) {
            if (it->getSocket() == fd) {
                items.erase(it);
                break;
            }
        }
    }

    void broadcast(const std::string& data, int excludeFd = -1) {
        for (const auto& s : items) {
            if (s.getSocket() != excludeFd) {
                s.sendPacket(data);
            }
        }
    }
    UserSession* getSessionByUsername(const std::string& name) {
    for (auto& s : items) {
        if (s.getUserInfo().getUsername() == name) return &s;
    }
    return nullptr;
}
};