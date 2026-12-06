#include "ipc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "logging.h"

bool8 sendHyrplandCommand(const char *command, char *response, uint64 resp_size) {
    if (!command || !response || resp_size < 2)
        return false;

    const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
    const char *instance_sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");

    if (!runtime_dir || !instance_sig) {
        avError("Error: Hyprland environment variables not set.");
        return false;
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;

    int written = snprintf(addr.sun_path, sizeof(addr.sun_path),
                           "%s/hypr/%s/.socket.sock", runtime_dir, instance_sig);
    if (written < 0 || (size_t)written >= sizeof(addr.sun_path)) {
        avError("Error: Socket path too long.");
        return false;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return false;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return false;
    }

    size_t length = strlen(command);
    size_t offset = 0;

    while (offset < length) {
        ssize_t n = write(fd, command + offset, length - offset);

        if (n <= 0) {
            perror("write");
            close(fd);
            return false;
        }

        offset += (size_t)n;
    }

    // Read the response ("ok" on success)
    ssize_t n = read(fd, response, resp_size - 1);
    if (n >= 0) {
        response[n] = '\0';
    } else {
        perror("read");
    }

    // Always close immediately to avoid blocking Hyprland's synchronous IPC loop
    close(fd);
    return n > 0 && strcmp(response, "ok") == 0;
}

// int main(void) {
//     char response[256];

//     // 1. Create a headless output named "HEADLESS-C" (name is optional)
//     if (send_hyprland_ipc("output create headless HEADLESS-C", response, sizeof(response)) == 0) {
//         avError("Create output response: %s", response);
//     }

//     // 2. (Optional) Configure resolution, refresh rate, position, and scale
//     if (send_hyprland_ipc("keyword monitor HEADLESS-C,1920x1080@60,auto,1", response, sizeof(response)) == 0) {
//         avError("Configure monitor response: %s", response);
//     }

//     // To remove it later, send: "output remove HEADLESS-C"
//     return 0;
// }