#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>

#define FTP_HOST   "lebavui.io.vn"
#define FTP_PORT   21
#define MSSV       "20241234"
#define NGAY_SINH  "03"

#define BUF_SIZE   4096
#define LINE_SIZE  512

static int tcp_connect(const char *host, int port)
{
    struct addrinfo hints, *res, *rp;
    char port_str[16];
    int fd = -1;

    memset(&hints, 0, sizeof hints);
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(port_str, sizeof port_str, "%d", port);

    if (getaddrinfo(host, port_str, &hints, &res) != 0) {
        perror("getaddrinfo");
        return -1;
    }
    for (rp = res; rp; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

static int read_line(int fd, char *buf, int maxlen)
{
    int n = 0;
    char c;
    while (n < maxlen - 1) {
        int r = recv(fd, &c, 1, 0);
        if (r <= 0) break;
        buf[n++] = c;
        if (c == '\n') break;
    }
    buf[n] = '\0';
    return n;
}

static int ftp_read_response(int fd, char *last_line, int last_size)
{
    char line[LINE_SIZE];
    int code = 0;

    while (1) {
        if (read_line(fd, line, sizeof line) <= 0) break;
        int len = strlen(line);
        while (len > 0 && (line[len-1]=='\r'||line[len-1]=='\n')) line[--len]='\0';
        printf("    << %s\n", line);

        if (len >= 4 && line[3] == ' ') {
            code = atoi(line);
            if (last_line) strncpy(last_line, line, last_size - 1);
            break;
        }
    }
    return code;
}

static int ftp_send(int fd, const char *cmd)
{
    if (strncmp(cmd, "PASS ", 5) == 0)
        printf("    >> PASS ****\n");
    else
        printf("    >> %s\n", cmd);

    char buf[LINE_SIZE];
    snprintf(buf, sizeof buf, "%s\r\n", cmd);
    return send(fd, buf, strlen(buf), 0);
}

static int parse_pasv(const char *resp, char *ip, int *port)
{
    const char *p = strchr(resp, '(');
    if (!p) return -1;
    p++;
    int h1,h2,h3,h4,p1,p2;
    if (sscanf(p, "%d,%d,%d,%d,%d,%d", &h1,&h2,&h3,&h4,&p1,&p2) != 6)
        return -1;
    sprintf(ip, "%d.%d.%d.%d", h1,h2,h3,h4);
    *port = p1 * 256 + p2;
    return 0;
}

static int open_data_channel(int ctrl, char *data_ip_out, int *data_port_out)
{
    char resp[LINE_SIZE];
    ftp_send(ctrl, "PASV");
    int code = ftp_read_response(ctrl, resp, sizeof resp);
    if (code != 227) { fprintf(stderr, "PASV that bai (code %d)\n", code); return -1; }

    char ip[64]; int port;
    if (parse_pasv(resp, ip, &port) < 0) {
        fprintf(stderr, "Khong phan tich duoc PASV\n"); return -1;
    }
    printf("    Data channel: %s:%d\n", ip, port);
    if (data_ip_out)   strcpy(data_ip_out, ip);
    if (data_port_out) *data_port_out = port;

    return tcp_connect(ip, port);
}

static int read_all(int data_fd, char **buf_out, int *out_len)
{
    int capacity = BUF_SIZE, len = 0;
    char *buf = malloc(capacity);
    if (!buf) return -1;

    while (1) {
        if (len + 1024 > capacity) {
            capacity *= 2;
            buf = realloc(buf, capacity);
            if (!buf) return -1;
        }
        int r = recv(data_fd, buf + len, capacity - len, 0);
        if (r <= 0) break;
        len += r;
    }
    buf[len] = '\0';
    *buf_out  = buf;
    *out_len  = len;
    return 0;
}

int main(void)
{
    char username[64], password[16];
    snprintf(username, sizeof username, "user_%s", MSSV);
    int mssv_len = strlen(MSSV);
    const char *last4 = (mssv_len >= 4) ? MSSV + mssv_len - 4 : MSSV;
    snprintf(password, sizeof password, "%s%s", last4, NGAY_SINH);

    printf("=== FTP CLIENT - Bai tap 04.02 ===\n");
    printf("Host    : %s:%d\n", FTP_HOST, FTP_PORT);
    printf("Username: %s\n", username);
    printf("Password: %s\n\n", password);

    printf("[1] Ket noi FTP server %s:%d ...\n", FTP_HOST, FTP_PORT);
    int ctrl = tcp_connect(FTP_HOST, FTP_PORT);
    if (ctrl < 0) { fprintf(stderr, "Khong the ket noi!\n"); return 1; }
    int code = ftp_read_response(ctrl, NULL, 0);
    if (code != 220) { fprintf(stderr, "Server khong san sang (code %d)\n", code); close(ctrl); return 1; }
    printf("    Ket noi thanh cong.\n\n");

    printf("[2] Dang nhap...\n");
    char cmd[LINE_SIZE];

    snprintf(cmd, sizeof cmd, "USER %s", username);
    ftp_send(ctrl, cmd);
    code = ftp_read_response(ctrl, NULL, 0);
    if (code != 331) { fprintf(stderr, "USER that bai (code %d)\n", code); close(ctrl); return 1; }

    snprintf(cmd, sizeof cmd, "PASS %s", password);
    ftp_send(ctrl, cmd);
    code = ftp_read_response(ctrl, NULL, 0);
    if (code != 230) { fprintf(stderr, "PASS that bai (code %d)\n", code); close(ctrl); return 1; }
    printf("    Dang nhap thanh cong!\n\n");

    printf("[3] Lay danh sach file...\n");
    int data_fd = open_data_channel(ctrl, NULL, NULL);
    if (data_fd < 0) { close(ctrl); return 1; }

    ftp_send(ctrl, "NLST");
    ftp_read_response(ctrl, NULL, 0);

    char *list_buf = NULL; int list_len = 0;
    read_all(data_fd, &list_buf, &list_len);
    close(data_fd);
    ftp_read_response(ctrl, NULL, 0);

    printf("    Danh sach file:\n%s\n", list_buf);

    char question_name[256] = {0};
    char *tok = strtok(list_buf, "\r\n");
    while (tok) {
        char *base = strrchr(tok, '/');
        const char *fname = base ? base + 1 : tok;
        if (strncmp(fname, "question_", 9) == 0 &&
            strcmp(fname + strlen(fname) - 4, ".txt") == 0) {
            strncpy(question_name, fname, sizeof question_name - 1);
            break;
        }
        tok = strtok(NULL, "\r\n");
    }
    free(list_buf);

    if (question_name[0] == '\0') {
        fprintf(stderr, "Khong tim thay file question_xxxxxx.txt!\n");
        ftp_send(ctrl, "QUIT");
        ftp_read_response(ctrl, NULL, 0);
        close(ctrl);
        return 1;
    }
    printf("    Tim thay: %s\n\n", question_name);

    printf("[4] Download: %s\n", question_name);
    data_fd = open_data_channel(ctrl, NULL, NULL);
    if (data_fd < 0) { close(ctrl); return 1; }

    snprintf(cmd, sizeof cmd, "RETR %s", question_name);
    ftp_send(ctrl, cmd);
    ftp_read_response(ctrl, NULL, 0);

    char *content = NULL; int content_len = 0;
    read_all(data_fd, &content, &content_len);
    close(data_fd);
    ftp_read_response(ctrl, NULL, 0);

    while (content_len > 0 &&
           (content[content_len-1]=='\r' || content[content_len-1]=='\n'))
        content[--content_len] = '\0';

    printf("    Noi dung (%d ky tu): %s\n\n", content_len, content);

    char *reversed = malloc(content_len + 1);
    for (int i = 0; i < content_len; i++)
        reversed[i] = content[content_len - 1 - i];
    reversed[content_len] = '\0';
    printf("    Chuoi dao nguoc   : %s\n\n", reversed);

    char answer_name[256];
    snprintf(answer_name, sizeof answer_name, "answer_%s",
             question_name + strlen("question_"));

    FILE *f = fopen(answer_name, "w");
    if (!f) { perror("fopen answer"); free(content); free(reversed); close(ctrl); return 1; }
    fputs(reversed, f);
    fclose(f);
    printf("[5] Tao file: %s\n    (Noi dung: %s)\n\n", answer_name, reversed);

    printf("[6] Upload: %s\n", answer_name);
    data_fd = open_data_channel(ctrl, NULL, NULL);
    if (data_fd < 0) { free(content); free(reversed); close(ctrl); return 1; }

    snprintf(cmd, sizeof cmd, "STOR %s", answer_name);
    ftp_send(ctrl, cmd);
    ftp_read_response(ctrl, NULL, 0);

    send(data_fd, reversed, content_len, 0);
    close(data_fd);
    ftp_read_response(ctrl, NULL, 0);
    printf("    Upload thanh cong!\n\n");

    printf("[7] Xac nhan - danh sach file sau upload:\n");
    data_fd = open_data_channel(ctrl, NULL, NULL);
    if (data_fd >= 0) {
        ftp_send(ctrl, "NLST");
        ftp_read_response(ctrl, NULL, 0);
        char *verify_buf = NULL; int verify_len = 0;
        read_all(data_fd, &verify_buf, &verify_len);
        close(data_fd);
        ftp_read_response(ctrl, NULL, 0);
        printf("%s\n", verify_buf);
        if (strstr(verify_buf, answer_name))
            printf("    File '%s' da co tren server!\n\n", answer_name);
        free(verify_buf);
    }

    ftp_send(ctrl, "QUIT");
    ftp_read_response(ctrl, NULL, 0);
    close(ctrl);

    printf("========== HOAN THANH ==========\n");
    printf("  Server       : %s\n", FTP_HOST);
    printf("  Username     : %s\n", username);
    printf("  Question file: %s\n", question_name);
    printf("  Answer file  : %s\n", answer_name);
    printf("  Noi dung goc : %s\n", content);
    printf("  Noi dung dao : %s\n", reversed);
    printf("================================\n");

    free(content);
    free(reversed);
    return 0;
}
