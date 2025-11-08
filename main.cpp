#include <libssh/libssh.h>
#include <libssh/server.h>
#include <iostream>
#include <thread>
#include <vector>
#include <mutex>
#include <string>
#include <algorithm>

#include <libssh/libssh.h>
#include <iostream>
#include <thread>
#include <vector>
#include <mutex>
#include <string>
#include <algorithm>
#include <cstring>
#include <sys/select.h>
#include <unistd.h>

std::vector<ssh_channel> clients;
std::mutex clients_mutex;

void broadcast(const std::string &msg, ssh_channel sender) {
    std::lock_guard<std::mutex> lock(clients_mutex);
    for (auto ch: clients) {
        if (ch != sender) {
            ssh_channel_write(ch, msg.c_str(), msg.size());
            ssh_channel_write(ch, "\n", 1);
        }
    }
}

void handle_client(ssh_channel channel) {
    {
        std::lock_guard<std::mutex> lock(clients_mutex);
        clients.push_back(channel);
    }

    // Приветственное сообщение
    std::string welcome = "=== Добро пожаловать в SSH-чат! ===\n";
    ssh_channel_write(channel, welcome.c_str(), welcome.size());

    char buffer[256];
    int nbytes;
    while ((nbytes = ssh_channel_read(channel, buffer, sizeof(buffer), 0)) > 0) {
        std::string msg(buffer, nbytes);
        std::cout << "Received: " << msg << std::endl;
        broadcast(msg, channel);
    }

    // Удаляем канал после отключения
    {
        std::lock_guard<std::mutex> lock(clients_mutex);
        clients.erase(std::remove(clients.begin(), clients.end(), channel), clients.end());
    }

    ssh_channel_send_eof(channel);
    ssh_channel_close(channel);
    ssh_channel_free(channel);
    std::cout << "Client disconnected\n";
}

int main() {
    ssh_bind sshbind = ssh_bind_new();
    if (!sshbind) {
        std::cerr << "Failed to create SSH bind\n";
        return 1;
    }

    // Настройки SSH-сервера
    ssh_bind_options_set(sshbind, SSH_BIND_OPTIONS_BINDADDR, "127.0.0.1");
    ssh_bind_options_set(sshbind, SSH_BIND_OPTIONS_BINDPORT_STR, "2222");
    ssh_bind_options_set(sshbind, SSH_BIND_OPTIONS_HOSTKEY, "ssh-rsa");
    ssh_bind_options_set(sshbind, SSH_BIND_OPTIONS_RSAKEY, "/etc/ssh/ssh_host_rsa_key");

    if (ssh_bind_listen(sshbind) < 0) {
        std::cerr << "Error listening: " << ssh_get_error(sshbind) << "\n";
        ssh_bind_free(sshbind);
        return 1;
    }

    std::cout << "✅ SSH chat server started on 127.0.0.1:2222\n";

    while (true) {
        ssh_session session = ssh_new();
        if (!session) continue;

        if (ssh_bind_accept(sshbind, session) != SSH_OK) {
            std::cerr << "❌ Error accepting connection: " << ssh_get_error(sshbind) << "\n";
            ssh_free(session);
            continue;
        }

        if (ssh_handle_key_exchange(session) != SSH_OK) {
            std::cerr << "❌ Key exchange error: " << ssh_get_error(session) << "\n";
            ssh_disconnect(session);
            ssh_free(session);
            continue;
        }

        // ====== Аутентификация ======
        bool authenticated = false;
        ssh_message message;

        while ((message = ssh_message_get(session)) != nullptr) {
            if (ssh_message_type(message) == SSH_REQUEST_AUTH &&
                ssh_message_subtype(message) == SSH_AUTH_METHOD_PASSWORD) {

                const char *username = ssh_message_auth_user(message);
                const char *password = ssh_message_auth_password(message);

                std::cout << "User: " << username << " trying password: " << password << "\n";


                ssh_message_auth_reply_success(message, 0);
                authenticated = true;
                ssh_message_free(message);
                break;

            } else {
                ssh_message_reply_default(message);
            }
            ssh_message_free(message);
        }

        if (!authenticated) {
            std::cerr << "Authentication failed\n";
            ssh_disconnect(session);
            ssh_free(session);
            continue;
        }
        std::cout << "Authenticated successfully\n";

        // ====== Ожидание открытия канала ======
        ssh_channel channel = nullptr;
        while ((message = ssh_message_get(session)) != nullptr) {
            if (ssh_message_type(message) == SSH_REQUEST_CHANNEL_OPEN &&
                ssh_message_subtype(message) == SSH_CHANNEL_SESSION) {

                channel = ssh_message_channel_request_open_reply_accept(message);
                ssh_message_free(message);
                std::cout << "Channel opened\n";
                break;
            }

            ssh_message_reply_default(message);
            ssh_message_free(message);
        }

        if (!channel) {
            std::cerr << "Client did not open a channel\n";
            ssh_disconnect(session);
            ssh_free(session);
            continue;
        }

        // ====== Ожидание запроса shell ======
        while ((message = ssh_message_get(session)) != nullptr) {
            if (ssh_message_type(message) == SSH_REQUEST_CHANNEL &&
                ssh_message_subtype(message) == SSH_CHANNEL_REQUEST_SHELL) {

                ssh_message_channel_request_reply_success(message);
                ssh_message_free(message);
                std::cout << "Shell started for user\n";
                break;
            }

            ssh_message_reply_default(message);
            ssh_message_free(message);
        }

        // ====== Запуск клиента в отдельном потоке ======
        std::thread(handle_client, channel).detach();
    }

    ssh_bind_free(sshbind);
    return 0;
}
