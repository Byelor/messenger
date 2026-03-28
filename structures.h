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

    std::string to_string() const {
        // Твоя логика формирования строки
        return std::to_string(username.size()) + username + 
               "15" + ip + 
               "4" + std::to_string(port);
    }

    // УПАКОВКА: превращаем объект в набор байтов
    std::string serialize() const {
        std::string packet;
        
        // 1. Длина ника (1 байт)
        uint8_t nameLen = static_cast<uint8_t>(username.size());
        packet.push_back(reinterpret_cast<char&>(nameLen));
        
        // 2. Сам ник
        packet.append(username);
        
        // 3. Порт (2 байта, переводим в сетевой порядок байт)
        uint16_t netPort = htons(static_cast<uint16_t>(port));
        packet.append(reinterpret_cast<char*>(&netPort), sizeof(netPort));
        
        return packet;
    }

    // РАСПАКОВКА: заполняем объект из набора байтов
    void deserialize(const std::string& packet) {
        if (packet.empty()) return;

        size_t offset = 0;

        // 1. Читаем длину ника (первый байт)
        uint8_t nameLen = static_cast<uint8_t>(packet[offset]);
        offset += 1;

        // 2. Читаем ник
        username = packet.substr(offset, nameLen);
        offset += nameLen;

        // 3. Читаем порт (следующие 2 байта)
        uint16_t netPort;
        memcpy(&netPort, &packet[offset], sizeof(netPort));
        port = ntohs(netPort); // Переводим обратно из сетевого порядка
    }
};


class Message : public Serializable{
    std::string text;
    public:
Message() : text("") {}
    Message(std::string t) : text(std::move(t)) {}

    // Геттер и сеттер
    std::string getText() const { return text; }
    void setText(const std::string& t) { text = t; }

    // УПАКОВКА (Serialize)
    std::string serialize() const {
        std::string packet;
        
        // 1. Записываем длину текста (4 байта)
        uint32_t len = htonl(static_cast<uint32_t>(text.size())); // перевод в сетевой порядок
        packet.append(reinterpret_cast<char*>(&len), sizeof(len));
        
        // 2. Добавляем сам текст
        packet.append(text);
        
        return packet;
    }

    // РАСПАКОВКА (Deserialize)
    void deserialize(const std::string& packet) {
        if (packet.size() < sizeof(uint32_t)) return;

        // 1. Читаем первые 4 байта (длину)
        uint32_t netLen;
        std::memcpy(&netLen, packet.data(), sizeof(uint32_t));
        uint32_t hostLen = ntohl(netLen); // перевод обратно в порядок хоста

        // 2. Извлекаем текст начиная с 4-го байта
        if (packet.size() >= sizeof(uint32_t) + hostLen) {
            text = packet.substr(sizeof(uint32_t), hostLen);
        }
    }
};


class Dialog : public Serializable{
private:
    Message* array;
    int count;    // текущее кол-во элементов
    int capacity; // размер выделенной памяти


        // Проверка, заполнен ли массив
    bool isFull() const {
        return count >= capacity;
    }

    // Увеличение памяти
    void reserve(int newCapacity) {
        if (newCapacity <= capacity) return;
        Message* newArray = new Message[newCapacity];
        for (int i = 0; i < count; ++i) {
            newArray[i] = std::move(array[i]);
        }
        delete[] array;
        array = newArray;
        capacity = newCapacity;
    }

public:
    // Дефолтный конструктор
    Dialog() : array(nullptr), count(0), capacity(0) {}

    // Конструктор с размером
    Dialog(int size) : count(0), capacity(size) {
        array = (size > 0) ? new Message[size] : nullptr;
    }

    // Деструктор
    ~Dialog() {
        delete[] array;
    }

    // Копирующий конструктор
    Dialog(const Dialog& other) : count(other.count), capacity(other.capacity) {
        array = new Message[capacity];
        for (int i = 0; i < count; ++i) {
            array[i] = other.array[i];
        }
    }

    // Перемещающий конструктор
    Dialog(Dialog&& other) noexcept : array(other.array), count(other.count), capacity(other.capacity) {
        other.array = nullptr;
        other.count = 0;
        other.capacity = 0;
    }

    // Оператор присваивания (копирование)
    Dialog& operator=(const Dialog& other) {
        if (this != &other) {
            delete[] array;
            count = other.count;
            capacity = other.capacity;
            array = new Message[capacity];
            for (int i = 0; i < count; ++i) {
                array[i] = other.array[i];
            }
        }
        return *this;
    }

    // Оператор присваивания (перемещение)
    Dialog& operator=(Dialog&& other) noexcept {
        if (this != &other) {
            delete[] array;
            array = other.array;
            count = other.count;
            capacity = other.capacity;
            other.array = nullptr;
            other.count = 0;
            other.capacity = 0;
        }
        return *this;
    }

    // Геттеры
    int getCount() const { return count; }
    Message getMessage(int index) const { return array[index]; }

    // УПАКОВКА (Сериализация всего диалога)
    std::string serialize() const override {
        std::string packet;
        
        // 1. Записываем количество сообщений (4 байта)
        uint32_t c = htonl(static_cast<uint32_t>(count));
        packet.append(reinterpret_cast<char*>(&c), sizeof(c));
        
        // 2. Сериализуем каждое сообщение и добавляем в пакет
        for (int i = 0; i < count; ++i) {
            std::string msgData = array[i].serialize();
            // Сначала пишем размер конкретного сообщения, чтобы знать, сколько байт выкусить при чтении
            uint32_t msgSize = htonl(static_cast<uint32_t>(msgData.size()));
            packet.append(reinterpret_cast<char*>(&msgSize), sizeof(msgSize));
            packet.append(msgData);
        }
        
        return packet;
    }

    // РАСПАКОВКА (Десериализация всего диалога)
    void deserialize(const std::string& data) override {
        if (data.size() < sizeof(uint32_t)) return;

        size_t offset = 0;
        
        // 1. Читаем количество сообщений
        uint32_t netCount;
        std::memcpy(&netCount, &data[offset], sizeof(uint32_t));
        int hostCount = ntohl(netCount);
        offset += sizeof(uint32_t);

        // 2. Очищаем текущий массив и готовим место
        delete[] array;
        count = 0;
        capacity = hostCount;
        array = new Message[capacity];

        // 3. Читаем каждое сообщение
        for (int i = 0; i < hostCount; ++i) {
            uint32_t netMsgSize;
            std::memcpy(&netMsgSize, &data[offset], sizeof(uint32_t));
            uint32_t msgSize = ntohl(netMsgSize);
            offset += sizeof(uint32_t);

            std::string msgData = data.substr(offset, msgSize);
            offset += msgSize;

            Message msg;
            msg.deserialize(msgData);
            add(msg); // Добавляем в наш массив
        }
    }


    // Добавление нового элемента
    void add(const Message& msg) {
        if (isFull()) {
            reserve(capacity == 0 ? 1 : capacity * 2);
        }
        array[count++] = msg;
    }



};

struct userAndSocket{
    UserInfo user;
    int userSocket;
};
