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

    // Геттеры (const гарантирует, что метод не меняет объект)
    std::string getUsername() const { return username; }
    std::string getIp() const { return ip; }
    int getPort() const { return port; }

    // Сеттеры
    void setUsername(const std::string& n) { username = n; }
    void setIp(const std::string& i) { ip = i; }
    void setPort(int p) { port = p; }


    // УПАКОВКА: превращаем объект в набор байтов
    std::string serialize() const {
        std::string packet;
        // 1. Длина ника (1 байт)
        uint8_t nameLen = static_cast<uint8_t>(username.size());
        packet.push_back(reinterpret_cast<char&>(nameLen));
        // 2. Сам ник
        packet.append(username);
        // 3. IP (4 байта)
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
        // 1. Длина ника
        uint8_t nameLen = static_cast<uint8_t>(packet[offset]);
        offset += 1;
        // 2. Ник
        username = packet.substr(offset, nameLen);
        offset += nameLen;
        // 3. IP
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
        // Если данные пустые (например, объект создан дефолтным конструктором)
        if (username.empty() && ip.empty()) {
            return "Unknown User";
        }
        
        // Формируем красивую строку: Ник [IP:Порт]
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
    uint64_t timestamp; // Новое поле: Unix-время
    std::string text;

public:
    // Конструкторы: по умолчанию ставим 0
    Message() : type(MessageType::TEXT), timestamp(0), text("") {}
    
    // В конструктор с параметрами тоже добавили время (по умолчанию 0, если не передали)
    Message(MessageType t, std::string txt, uint64_t ts = 0) 
        : type(t), timestamp(ts), text(std::move(txt)) {}

    // --- Геттеры и сеттеры ---
    MessageType getType() const { return type; }
    void setType(MessageType t) { type = t; }

    uint64_t getTimestamp() const { return timestamp; }
    void setTimestamp(uint64_t ts) { timestamp = ts; }

    std::string getText() const { return text; }
    void setText(const std::string& t) { text = t; }

    // --- УПАКОВКА ---
    std::string serialize() const override {
        std::string inner;
        
        // 1. Тип (1 байт)
        uint8_t t = static_cast<uint8_t>(type);
        inner.push_back(static_cast<char>(t));

        // 2. ВРЕМЯ (8 байт, приводим к сетевому порядку байт)
        uint64_t netTs = htonll(timestamp); 
        inner.append(reinterpret_cast<const char*>(&netTs), sizeof(netTs));
        
        // 3. Длина текста (4 байта)
        uint32_t len = htonl(static_cast<uint32_t>(text.size()));
        inner.append(reinterpret_cast<const char*>(&len), sizeof(len));
        
        // 4. Текст
        inner.append(text);

        // 5. Внешний prefix (длина всего пакета)
        std::string packet;
        uint32_t totalLen = htonl(static_cast<uint32_t>(inner.size()));
        packet.append(reinterpret_cast<const char*>(&totalLen), sizeof(totalLen));
        packet.append(inner);
        
        return packet;
    }

    // --- РАСПАКОВКА ---
    void deserialize(const std::string& packet) override {
        size_t offset = sizeof(uint32_t); // пропускаем внешний prefix
        
        // Проверка на минимальный размер пакета: 
        // 1 байт (тип) + 8 байт (время) + 4 байта (длина текста) = 13 байт
        if (packet.size() < offset + 1 + sizeof(uint64_t) + sizeof(uint32_t)) return;

        // 1. Тип
        type = static_cast<MessageType>(packet[offset]);
        offset += 1;

        // 2. ВРЕМЯ
        uint64_t netTs;
        std::memcpy(&netTs, &packet[offset], sizeof(uint64_t));
        timestamp = ntohll(netTs); // Возвращаем в порядок байт хоста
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
        // 1. Форматируем время с датой
        std::string timeStr = "--.--.---- --:--:--";
        if (timestamp != 0) {
            std::time_t rawtime = static_cast<std::time_t>(timestamp);
            struct tm * timeinfo = std::localtime(&rawtime);
            char buffer[30];
            std::strftime(buffer, sizeof(buffer), "%d.%m.%Y %H:%M:%S", timeinfo);
            timeStr = buffer;
        }

        // 2. Формируем итоговую строку в зависимости от типа сообщения
        if (type == MessageType::TEXT) {
            // Обычное текстовое сообщение
            return "[" + timeStr + "] " + text;
        } 
        else if (type == MessageType::USER_DISCONNECTED) {
            // Системное уведомление об отключении
            return "[" + timeStr + "] [System]: User " + text + " disconnected";
        }
        else if (type == MessageType::USER_CONNECTED) {
            // Системное уведомление о подключении
            return "[" + timeStr + "] [System]: User " + text + " connected";
        }

        // Резервный вариант для остальных (служебных) типов, 
        // которые обычно не выводятся на экран напрямую
        return "[" + timeStr + "] [Type: " + std::to_string(static_cast<int>(type)) + "] " + text;
    }
};


// 1. Базовый шаблонный класс для хранения (Инфраструктура)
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

    // Универсальный доступ по индексу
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
    
    // Для удобства можно добавить итераторы, чтобы работал range-based for
    auto begin() { return items.begin(); }
    auto end() { return items.end(); }
    auto begin() const { return items.begin(); }
    auto end() const { return items.end(); }
};

// 2. Конкретный класс (Бизнес-логика сериализации)
class Dialog : public Storage<Message>, public Serializable {
public:
    // УПАКОВКА (Сериализация всего диалога)
    std::string serialize() const override {
        std::string packet;
        
        // 1. Записываем количество сообщений (4 байта)
        uint32_t c = htonl(static_cast<uint32_t>(items.size()));
        packet.append(reinterpret_cast<const char*>(&c), sizeof(c));
        
        // 2. Сериализуем каждое сообщение
        for (const auto& msg : items) {
            std::string msgData = msg.serialize();
            uint32_t msgSize = htonl(static_cast<uint32_t>(msgData.size()));
            
            packet.append(reinterpret_cast<const char*>(&msgSize), sizeof(msgSize));
            packet.append(msgData);
        }
        
        return packet;
    }

    // РАСПАКОВКА (Десериализация всего диалога) 
    // Сделать так, чтобы диалог добавлялся под уже существующий, чтобы пришедшие сперва сообщения наслоились поверх старых и хронология соблюдалась
    void deserialize(const std::string& data) override {
        clear(); // Очищаем вектор перед новой загрузкой
        if (data.size() < sizeof(uint32_t)) return;

        size_t offset = 0;
        
        // 1. Читаем количество сообщений
        uint32_t netCount;
        std::memcpy(&netCount, &data[offset], sizeof(uint32_t));
        int hostCount = ntohl(netCount);
        offset += sizeof(uint32_t);

        // Мы можем заранее зарезервировать память, чтобы избежать реаллокаций
        items.reserve(hostCount);

        // 2. Читаем каждое сообщение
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
    // Находим нужную сессию по сокету, чтобы обновить ник или отправить данные
    UserSession* getSessionBySocket(int fd) {
        for (auto& s : items) {
            if (s.getSocket() == fd) return &s;
        }
        return nullptr;
    }

    // Удаление из вектора, когда клиент отвалился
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