#include <winsock2.h>
#include <windows.h>
#include <direct.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#pragma comment(lib, "ws2_32.lib")

#define PORT 8080
#define BUF_SIZE 65536
#define MAX_TOKENS 512

typedef struct {
    char token[65];
    char contact[128];
} Session;

static Session sessions[MAX_TOKENS];
static int session_count = 0;

static void ensure_data_dir(void) {
    _mkdir("data");
}

static unsigned long long fnv1a(const char *s) {
    unsigned long long hash = 1469598103934665603ULL;
    while (*s) {
        hash ^= (unsigned char)*s++;
        hash *= 1099511628211ULL;
    }
    return hash;
}

static void make_token(char *out, size_t n) {
    static const char hex[] = "0123456789abcdef";
    unsigned int seed = (unsigned int)time(NULL) ^ (unsigned int)GetCurrentProcessId() ^ rand();
    srand(seed);
    for (size_t i = 0; i + 1 < n; i++) out[i] = hex[rand() % 16];
    out[n - 1] = '\0';
}

static int file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static const char *mime_type(const char *path) {
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";
    if (strcmp(ext, ".html") == 0) return "text/html; charset=utf-8";
    if (strcmp(ext, ".css") == 0) return "text/css; charset=utf-8";
    if (strcmp(ext, ".js") == 0) return "application/javascript; charset=utf-8";
    if (strcmp(ext, ".json") == 0) return "application/json; charset=utf-8";
    if (strcmp(ext, ".svg") == 0) return "image/svg+xml";
    return "application/octet-stream";
}

static void send_response(SOCKET client, int status, const char *status_text, const char *type, const char *body) {
    char header[512];
    int len = body ? (int)strlen(body) : 0;
    int hlen = snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nAccess-Control-Allow-Origin: *\r\nAccess-Control-Allow-Headers: Content-Type, Authorization\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS\r\nConnection: close\r\n\r\n",
        status, status_text, type, len);
    send(client, header, hlen, 0);
    if (len) send(client, body, len, 0);
}

static int header_int(const char *request, const char *name) {
    const char *p = strstr(request, name);
    if (!p) return 0;
    p += strlen(name);
    while (*p == ' ' || *p == '\t') p++;
    return atoi(p);
}

static void clean_field(char *value) {
    char cleaned[512];
    size_t j = 0;
    while (*value == ' ' || *value == '\t' || *value == '\r' || *value == '\n') value++;
    for (size_t i = 0; value[i] && j + 1 < sizeof(cleaned); i++) {
        char ch = value[i];
        if (ch == '|' || ch == '\r' || ch == '\n') ch = ' ';
        cleaned[j++] = ch;
    }
    while (j > 0 && (cleaned[j - 1] == ' ' || cleaned[j - 1] == '\t')) j--;
    cleaned[j] = '\0';
    strcpy(value, cleaned);
}

static int valid_contact(const char *contact) {
    size_t len = strlen(contact);
    int has_at = strchr(contact, '@') != NULL;
    int digit_count = 0;
    if (len < 5 || len >= 120) return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)contact[i];
        if (ch >= '0' && ch <= '9') digit_count++;
        if (!(isalnum(ch) || ch == '@' || ch == '.' || ch == '_' || ch == '-' || ch == '+')) return 0;
    }
    return has_at || digit_count >= 10;
}

static void json_escape(const char *in, char *out, size_t outn) {
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 2 < outn; i++) {
        if (in[i] == '"' || in[i] == '\\') {
            if (j + 3 >= outn) break;
            out[j++] = '\\';
            out[j++] = in[i];
        } else if ((unsigned char)in[i] < 32) {
            out[j++] = ' ';
        } else {
            out[j++] = in[i];
        }
    }
    out[j] = '\0';
}

static int extract_json_string(const char *body, const char *key, char *out, size_t outn) {
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(body, pattern);
    if (!p) return 0;
    p = strchr(p + strlen(pattern), ':');
    if (!p) return 0;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '"') return 0;
    p++;
    size_t j = 0;
    while (*p && *p != '"' && j + 1 < outn) {
        if (*p == '\\' && p[1]) p++;
        out[j++] = *p++;
    }
    out[j] = '\0';
    return j > 0;
}

static int contact_exists(const char *contact) {
    FILE *f = fopen("data/users.db", "r");
    char line[512], c[128];
    if (!f) return 0;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%127[^|]|", c) == 1 && strcmp(c, contact) == 0) {
            fclose(f);
            return 1;
        }
    }
    fclose(f);
    return 0;
}

static int verify_user(const char *contact, const char *password, char *name, size_t namen) {
    FILE *f = fopen("data/users.db", "r");
    char line[1024], c[128], n[128], salt[64], hash[64], combo[512], expected[64];
    if (!f) return 0;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%127[^|]|%127[^|]|%63[^|]|%63[^\n]", c, n, salt, hash) == 4 && strcmp(c, contact) == 0) {
            snprintf(combo, sizeof(combo), "%s:%s", salt, password);
            snprintf(expected, sizeof(expected), "%llx", fnv1a(combo));
            fclose(f);
            if (strcmp(expected, hash) == 0) {
                strncpy(name, n, namen - 1);
                name[namen - 1] = '\0';
                return 1;
            }
            return 0;
        }
    }
    fclose(f);
    return 0;
}

static const char *auth_contact(const char *request) {
    const char *p = strstr(request, "Authorization: Bearer ");
    static char token[65];
    if (!p) return NULL;
    p += strlen("Authorization: Bearer ");
    size_t i = 0;
    while (*p && *p != '\r' && *p != '\n' && i < sizeof(token) - 1) token[i++] = *p++;
    token[i] = '\0';
    for (int s = 0; s < session_count; s++) {
        if (strcmp(sessions[s].token, token) == 0) return sessions[s].contact;
    }
    return NULL;
}

static void add_notification(const char *contact, const char *kind, const char *message) {
    FILE *f = fopen("data/notifications.db", "a");
    if (!f) return;
    fprintf(f, "%lld|%s|%s|%s\n", (long long)time(NULL), contact, kind, message);
    fclose(f);
}

static void handle_sample_alerts(SOCKET client, const char *request) {
    const char *contact = auth_contact(request);
    if (!contact) {
        send_response(client, 401, "Unauthorized", "application/json", "{\"ok\":false,\"message\":\"Login required.\"}");
        return;
    }
    add_notification(contact, "reminder", "Travel reminder: reach domestic terminals 2 hours early and international terminals 3 hours early.");
    add_notification(contact, "gate", "Gate alert preview: FlyingPass will notify you when gate or timing updates are added to your booking.");
    add_notification(contact, "offer", "Recommendation: Dubai, Singapore, Paris, Tokyo and Cape Town are trending famous-place searches.");
    send_response(client, 200, "OK", "application/json", "{\"ok\":true,\"message\":\"Customer alert previews added.\"}");
}

static void handle_register(SOCKET client, const char *body) {
    char name[128], contact[128], password[128], salt[64], combo[512], hash[64];
    if (!extract_json_string(body, "name", name, sizeof(name)) ||
        !extract_json_string(body, "contact", contact, sizeof(contact)) ||
        !extract_json_string(body, "password", password, sizeof(password))) {
        send_response(client, 400, "Bad Request", "application/json", "{\"ok\":false,\"message\":\"Name, email/mobile and password are required.\"}");
        return;
    }
    clean_field(name);
    clean_field(contact);
    clean_field(password);
    if (strlen(name) < 2 || !valid_contact(contact) || strlen(password) < 6) {
        send_response(client, 400, "Bad Request", "application/json", "{\"ok\":false,\"message\":\"Enter a valid name, email/mobile and password of at least 6 characters.\"}");
        return;
    }
    if (contact_exists(contact)) {
        send_response(client, 409, "Conflict", "application/json", "{\"ok\":false,\"message\":\"This email or mobile is already registered. Please login instead.\"}");
        return;
    }
    snprintf(salt, sizeof(salt), "%llx", fnv1a(contact) ^ (unsigned long long)time(NULL));
    snprintf(combo, sizeof(combo), "%s:%s", salt, password);
    snprintf(hash, sizeof(hash), "%llx", fnv1a(combo));
    FILE *f = fopen("data/users.db", "a");
    if (!f) {
        send_response(client, 500, "Server Error", "application/json", "{\"ok\":false,\"message\":\"Could not save user.\"}");
        return;
    }
    fprintf(f, "%s|%s|%s|%s\n", contact, name, salt, hash);
    fclose(f);
    add_notification(contact, "confirmation", "Welcome to FlyingPass. Your account is ready.");
    send_response(client, 200, "OK", "application/json", "{\"ok\":true,\"message\":\"Registration successful. Please login.\"}");
}

static void handle_login(SOCKET client, const char *body) {
    char contact[128], password[128], name[128], token[65], escname[256], json[512];
    if (!extract_json_string(body, "contact", contact, sizeof(contact)) ||
        !extract_json_string(body, "password", password, sizeof(password))) {
        send_response(client, 400, "Bad Request", "application/json", "{\"ok\":false,\"message\":\"Email/mobile and password are required.\"}");
        return;
    }
    clean_field(contact);
    clean_field(password);
    if (!verify_user(contact, password, name, sizeof(name))) {
        send_response(client, 401, "Unauthorized", "application/json", "{\"ok\":false,\"message\":\"Invalid login details.\"}");
        return;
    }
    make_token(token, sizeof(token));
    if (session_count < MAX_TOKENS) {
        strcpy(sessions[session_count].token, token);
        strcpy(sessions[session_count].contact, contact);
        session_count++;
    }
    json_escape(name, escname, sizeof(escname));
    snprintf(json, sizeof(json), "{\"ok\":true,\"token\":\"%s\",\"user\":{\"name\":\"%s\",\"contact\":\"%s\"}}", token, escname, contact);
    add_notification(contact, "confirmation", "Login confirmed on FlyingPass.");
    send_response(client, 200, "OK", "application/json", json);
}

static void handle_booking(SOCKET client, const char *request, const char *body) {
    const char *contact = auth_contact(request);
    char from[128] = {0}, to[128] = {0}, date[32] = {0}, passengers[16] = {0}, fare[32] = {0}, payment_method[32] = {0}, payment_detail[128] = {0}, msg[512];
    if (!contact) {
        send_response(client, 401, "Unauthorized", "application/json", "{\"ok\":false,\"message\":\"Login required.\"}");
        return;
    }
    extract_json_string(body, "from", from, sizeof(from));
    extract_json_string(body, "to", to, sizeof(to));
    extract_json_string(body, "date", date, sizeof(date));
    extract_json_string(body, "passengers", passengers, sizeof(passengers));
    extract_json_string(body, "fare", fare, sizeof(fare));
    extract_json_string(body, "paymentMethod", payment_method, sizeof(payment_method));
    extract_json_string(body, "paymentDetail", payment_detail, sizeof(payment_detail));
    if (!from[0] || !to[0] || !date[0]) {
        send_response(client, 400, "Bad Request", "application/json", "{\"ok\":false,\"message\":\"Route and travel date are required.\"}");
        return;
    }
    if (!payment_detail[0]) {
        send_response(client, 400, "Bad Request", "application/json", "{\"ok\":false,\"message\":\"Payment details are required.\"}");
        return;
    }
    long id = (long)time(NULL);
    FILE *f = fopen("data/bookings.db", "a");
    if (!f) {
        send_response(client, 500, "Server Error", "application/json", "{\"ok\":false,\"message\":\"Could not save booking.\"}");
        return;
    }
    fprintf(f, "%ld|%s|%s|%s|%s|%s|%s|%s|%s|Confirmed\n", id, contact, from, to, date, passengers[0] ? passengers : "1", fare[0] ? fare : "0", payment_method[0] ? payment_method : "UPI", payment_detail);
    fclose(f);
    snprintf(msg, sizeof(msg), "Booking %ld confirmed: %s to %s on %s. Payment via %s recorded.", id, from, to, date, payment_method[0] ? payment_method : "UPI");
    add_notification(contact, "payment", msg);
    snprintf(msg, sizeof(msg), "Reminder for booking %ld: check visa, baggage and airport reporting time before departure.", id);
    add_notification(contact, "reminder", msg);
    snprintf(msg, sizeof(msg), "Gate updates for booking %ld will appear here when the airline shares airport changes.", id);
    add_notification(contact, "gate", msg);
    send_response(client, 200, "OK", "application/json", "{\"ok\":true,\"message\":\"Booking confirmed and payment notification created.\"}");
}

static void handle_cancel(SOCKET client, const char *request, const char *body) {
    const char *contact = auth_contact(request);
    char id[64], msg[256];
    if (!contact) {
        send_response(client, 401, "Unauthorized", "application/json", "{\"ok\":false,\"message\":\"Login required.\"}");
        return;
    }
    if (!extract_json_string(body, "bookingId", id, sizeof(id))) {
        send_response(client, 400, "Bad Request", "application/json", "{\"ok\":false,\"message\":\"Booking id is required.\"}");
        return;
    }
    snprintf(msg, sizeof(msg), "Cancellation request received for booking %s. Refund process has started.", id);
    add_notification(contact, "cancellation", msg);
    send_response(client, 200, "OK", "application/json", "{\"ok\":true,\"message\":\"Cancellation notification created.\"}");
}

static void handle_notifications(SOCKET client, const char *request) {
    const char *contact = auth_contact(request);
    char *json = malloc(65536);
    char line[2048], ts[32], c[128], kind[64], msg[1024], esc[1400];
    int first = 1;
    if (!contact) {
        send_response(client, 401, "Unauthorized", "application/json", "{\"ok\":false,\"message\":\"Login required.\"}");
        return;
    }
    strcpy(json, "{\"ok\":true,\"items\":[");
    FILE *f = fopen("data/notifications.db", "r");
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            if (sscanf(line, "%31[^|]|%127[^|]|%63[^|]|%1023[^\n]", ts, c, kind, msg) == 4 && strcmp(c, contact) == 0) {
                json_escape(msg, esc, sizeof(esc));
                if (!first) strcat(json, ",");
                first = 0;
                strcat(json, "{\"time\":\"");
                strcat(json, ts);
                strcat(json, "\",\"kind\":\"");
                strcat(json, kind);
                strcat(json, "\",\"message\":\"");
                strcat(json, esc);
                strcat(json, "\"}");
            }
        }
        fclose(f);
    }
    strcat(json, "]}");
    send_response(client, 200, "OK", "application/json", json);
    free(json);
}

static void serve_file(SOCKET client, const char *url) {
    char path[512];
    if (strcmp(url, "/") == 0) snprintf(path, sizeof(path), "public/index.html");
    else snprintf(path, sizeof(path), "public%s", url);
    for (char *p = path; *p; p++) if (*p == '/') *p = '\\';
    if (strstr(path, "..") || !file_exists(path)) {
        send_response(client, 404, "Not Found", "text/plain; charset=utf-8", "Not found");
        return;
    }
    FILE *f = fopen(path, "rb");
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    rewind(f);
    char *body = malloc(len + 1);
    fread(body, 1, len, f);
    fclose(f);
    body[len] = '\0';
    send_response(client, 200, "OK", mime_type(path), body);
    free(body);
}

static void handle_client(SOCKET client) {
    char request[BUF_SIZE], method[8], url[256];
    int received = recv(client, request, sizeof(request) - 1, 0);
    if (received <= 0) return;
    request[received] = '\0';
    char *body_start = strstr(request, "\r\n\r\n");
    if (body_start) {
        int header_len = (int)(body_start + 4 - request);
        int content_length = header_int(request, "Content-Length:");
        while (content_length > 0 && received < header_len + content_length && received < (int)sizeof(request) - 1) {
            int more = recv(client, request + received, (int)sizeof(request) - 1 - received, 0);
            if (more <= 0) break;
            received += more;
            request[received] = '\0';
        }
    }
    sscanf(request, "%7s %255s", method, url);
    char *body = strstr(request, "\r\n\r\n");
    body = body ? body + 4 : "";
    if (strcmp(method, "OPTIONS") == 0) {
        send_response(client, 200, "OK", "application/json", "{}");
    } else if (strcmp(method, "POST") == 0 && strcmp(url, "/api/register") == 0) {
        handle_register(client, body);
    } else if (strcmp(method, "POST") == 0 && strcmp(url, "/api/login") == 0) {
        handle_login(client, body);
    } else if (strcmp(method, "POST") == 0 && strcmp(url, "/api/book") == 0) {
        handle_booking(client, request, body);
    } else if (strcmp(method, "POST") == 0 && strcmp(url, "/api/cancel") == 0) {
        handle_cancel(client, request, body);
    } else if (strcmp(method, "POST") == 0 && strcmp(url, "/api/sample-alerts") == 0) {
        handle_sample_alerts(client, request);
    } else if (strcmp(method, "GET") == 0 && strcmp(url, "/api/notifications") == 0) {
        handle_notifications(client, request);
    } else {
        serve_file(client, url);
    }
}

int main(void) {
    WSADATA wsa;
    SOCKET server_fd;
    struct sockaddr_in address;
    ensure_data_dir();
    WSAStartup(MAKEWORD(2, 2), &wsa);
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(PORT);
    bind(server_fd, (struct sockaddr *)&address, sizeof(address));
    listen(server_fd, 16);
    printf("FlyingPass running at http://localhost:%d\n", PORT);
    while (1) {
        SOCKET client = accept(server_fd, NULL, NULL);
        if (client != INVALID_SOCKET) {
            handle_client(client);
            closesocket(client);
        }
    }
    closesocket(server_fd);
    WSACleanup();
    return 0;
}
