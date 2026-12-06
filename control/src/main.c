
#include <cui/cui.h>
#include <cui/cui_app.h>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#define CALIBRATION_SOCKET "/tmp/displayMapper.sock"

typedef struct {
    double surfaceWidth;
    double surfaceHeight;

    double angle;

    double x;
    double y;
    double z;
} CalibrationConfig;

static bool sendCalibrationCommand(
    const char *command,
    char *status,
    size_t statusSize
) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);

    if (fd < 0) {
        snprintf(status, statusSize, "Socket error: %s", strerror(errno));
        return false;
    }

    struct sockaddr_un address = {
        .sun_family = AF_UNIX
    };

    snprintf(
        address.sun_path,
        sizeof(address.sun_path),
        "%s",
        CALIBRATION_SOCKET
    );

    if (connect(fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        int error = errno;
        close(fd);

        snprintf(status, statusSize, "Connection failed: %s",
                 strerror(error));
        return false;
    }

    char buffer[128];
    int length = snprintf(buffer, sizeof(buffer), "%s\n", command);

    if (length < 0 || (size_t)length >= sizeof(buffer)) {
        close(fd);
        snprintf(status, statusSize, "Command too long");
        return false;
    }

    size_t sent = 0;

    while (sent < (size_t)length) {
        ssize_t count = send(
            fd,
            buffer + sent,
            (size_t)length - sent,
            MSG_NOSIGNAL
        );

        if (count < 0) {
            if (errno == EINTR)
                continue;

            int error = errno;
            close(fd);

            snprintf(status, statusSize, "Send failed: %s",
                     strerror(error));
            return false;
        }

        if (count == 0) {
            close(fd);
            snprintf(status, statusSize, "Connection closed");
            return false;
        }

        sent += (size_t)count;
    }

    close(fd);

    snprintf(status, statusSize, "Sent: %s", command);
    return true;
}

static void sendSurface(
    CalibrationConfig *config,
    char *status,
    size_t statusSize
) {
    char command[128];

    snprintf(
        command,
        sizeof(command),
        "surface %.9g %.9g",
        config->surfaceWidth,
        config->surfaceHeight
    );

    sendCalibrationCommand(command, status, statusSize);
}

static void sendValue(
    const char *name,
    double value,
    char *status,
    size_t statusSize
) {
    char command[128];

    snprintf(command, sizeof(command), "%s %.9g", name, value);

    sendCalibrationCommand(command, status, statusSize);
}

static void sendQuit(
    char *status,
    size_t statusSize
) {
    char command[128];

    snprintf(command, sizeof(command), "quit");

    sendCalibrationCommand(command, status, statusSize);
}


#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <stdlib.h>

int main(void) {

    int a = system("systemctl --user start displayMapper-core.service");
    (void)a;

    cui_app *app = cui_app_create(&(cui_app_desc){
        .title = "Display Mapper Calibration",
        .width = 560,
        .height = 580
    });

    if (!app)
        return 1;

    // Initial UI values. These are not read from the server.
    CalibrationConfig config = {
        .surfaceWidth = 0.48,
        .surfaceHeight = 0.27,

        .angle = 0.0,

        .x = 0.0,
        .y = 0.0,
        .z = 1.0
    };

    char status[160] = "Waiting for changes...";

    
    while (cui_app_frame(app)) {
        cui_ctx *ui = cui_app_ui(app);

        cui_column(ui, .pad = 24, .gap = 16) {

            cui_heading(ui, "Projection surface", 2);

            cui_row(ui, .gap = 12) {
                cui_number(
                    ui, "surface-width",
                    &config.surfaceWidth,
                    0.001, 100.0,
                    .label = "Width",
                    .step = 0.01,
                    .decimals = 3,
                    .suffix = "m"
                );

                cui_number(
                    ui, "surface-height",
                    &config.surfaceHeight,
                    0.001, 100.0,
                    .label = "Height",
                    .step = 0.01,
                    .decimals = 3,
                    .suffix = "m"
                );
            }

            cui_heading(ui, "Rotation", 2);

            cui_number(
                ui, "angle",
                &config.angle,
                -360.0, 360.0,
                .label = "Angle",
                .step = 1.0,
                .decimals = 2
            );

            cui_heading(ui, "Viewing position", 2);

            cui_row(ui, .gap = 12) {
                cui_number(
                    ui, "position-x",
                    &config.x,
                    -100.0, 100.0,
                    .label = "X",
                    .step = 0.01,
                    .decimals = 3,
                    .suffix = "m"
                );

                cui_number(
                    ui, "position-y",
                    &config.y,
                    -100.0, 100.0,
                    .label = "Y",
                    .step = 0.01,
                    .decimals = 3,
                    .suffix = "m"
                );
            }

            cui_number(
                ui, "position-z",
                &config.z,
                0.001, 100.0,
                .label = "Z",
                .step = 0.01,
                .decimals = 3,
                .suffix = "m"
            );

            cui_separator(ui);

            if (cui_button(ui, "Apply configuration")) {
                sendSurface(&config, status, sizeof(status));
                sendValue("angle", config.angle, status, sizeof(status));
                sendValue("x", config.x, status, sizeof(status));
                sendValue("y", config.y, status, sizeof(status));
                sendValue("z", config.z, status, sizeof(status));
            }

            cui_separator(ui);

            if(cui_button(ui, "Stop")){
                sendQuit(status, sizeof(status));
            }

            cui_secondary(ui, status);

            

            

        }
    }


    cui_app_destroy(app);
    return 0;
}
