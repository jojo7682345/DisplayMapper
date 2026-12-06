#include "application.h"


#include <AvUtils/avMath.h>
#include <math.h>

#include "logging.h"

#define _GNU_SOURCE
#define __USE_GNU
#include <sys/socket.h>
#include <sys/un.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>
#include <sys/stat.h>

float dot(vec3 a, vec3 b){
    return a.x*b.x+a.y*b.y+a.z*b.z;
}

vec3 cross(vec3 a, vec3 b){
    return (vec3){.x=a.y*b.z-a.z*b.y,.y=a.z*b.x-a.x*b.z, .z=a.x*b.y-a.y*b.x};
}

vec3 sub(vec3 a, vec3 b){
    return (vec3){.x=a.x-b.x,.y=a.y-b.y, .z=a.z-b.z};
}

vec3 add(vec3 a, vec3 b){
    return (vec3){.x=a.x+b.x,.y=a.y+b.y, .z=a.z+b.z};
}

vec3 mul(vec3 a, float b){
    return (vec3){a.x*b,a.y*b,a.z*b};
}

vec3 vmul(Mat4 a, vec3 b) {
    float c[4] = {
        b.m[0],
        b.m[1],
        b.m[2],
        1.0f
    };

    float res[4] = {0};

    for(uint32 row = 0; row < 4; row++) {
        for(uint32 col = 0; col < 4; col++) {
            res[row] += a.m[row][col] * c[col];
        }
    }

    if(fabsf(res[3]) < 0.000001f) {
        // Point is at, or extremely close to, infinity.
        return (vec3){0};
    }

    return (vec3) {
        .m[0] = res[0] / res[3],
        .m[1] = res[1] / res[3],
        .m[2] = res[2] / res[3]
    };
}

Mat4 mmul(Mat4 a, Mat4 b) {
    Mat4 result = {0};

    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 4; col++) {
            for (int k = 0; k < 4; k++) {
                result.m[row][col] += a.m[row][k] * b.m[k][col];
            }
        }
    }

    return result;
}

Mat4 transpose(Mat4 a){
     Mat4 result = {0};

    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 4; col++) {
            result.m[row][col] = a.m[col][row];
        }
    }

    return result;
}


float length(vec3 a){
    return sqrtf(a.x*a.x + a.y*a.y + a.z*a.z);
}

vec3 normalize(vec3 a){
    float len = length(a);
    if(len==0){
        return (vec3){0};
    }
    return (vec3){.x=a.x/len, .y=a.y/len, .z=a.z/len};
}


float angle(vec3 a, vec3 b) {
    float denominator = length(a) * length(b);

    if (denominator == 0.0f)
        return 0.0f;

    float cosine = dot(a, b) / denominator;
    cosine = fmaxf(-1.0f, fminf(1.0f, cosine));

    return acosf(cosine)*((180.0f)/(M_PI));
}

vec3 project(vec3 a, vec3 b){
    return mul(b, (dot(a,b))/(dot(b,b)));
}

#include <stdio.h>

void printMat(const char* name, Mat4 a){
    printf("%s = [ \n\t%.2f %.2f %.2f %.2f\n\t%.2f %.2f %.2f %.2f\n\t%.2f %.2f %.2f %.2f\n\t%.2f %.2f %.2f %.2f\n];\n", 
        name,
        a.m[0][0],
        a.m[0][1],
        a.m[0][2],
        a.m[0][3],
        a.m[1][0],
        a.m[1][1],
        a.m[1][2],
        a.m[1][3],
        a.m[2][0],
        a.m[2][1],
        a.m[2][2],
        a.m[2][3],
        a.m[3][0],
        a.m[3][1],
        a.m[3][2],
        a.m[3][3]
    );
}

Mat4 constructPerspectiveProjection(
    vec3 viewpoint,
    vec3 monitorCenter,
    vec3 monitorNormal
) {
    Mat4 result = {0};

    float a = dot(
        sub(monitorCenter, viewpoint),
        monitorNormal
    );

    float centerDotNormal = dot(
        monitorCenter,
        monitorNormal
    );

    // Upper-left 3x3 matrix.
    for(uint32 row = 0; row < 3; row++) {
        for(uint32 col = 0; col < 3; col++) {
            result.m[row][col] =
                (row == col ? a : 0.0f) +
                viewpoint.m[row] * monitorNormal.m[col];
        }
    }

    // Upper-right column.
    for(uint32 row = 0; row < 3; row++) {
        result.m[row][3] =
            -viewpoint.m[row] * centerDotNormal;
    }

    // Bottom row.
    result.m[3][0] = monitorNormal.x;
    result.m[3][1] = monitorNormal.y;
    result.m[3][2] = monitorNormal.z;
    result.m[3][3] = -dot(viewpoint, monitorNormal);

    // Flip the entire matrix so points in front of the
    // viewer have positive clip-space W.
    for(uint32 row = 0; row < 4; row++) {
        for(uint32 col = 0; col < 4; col++) {
            result.m[row][col] *= -1.0f;
        }
    }

    // Map projected depth to Vulkan NDC depth 0.5.
    for(uint32 col = 0; col < 4; col++) {
        result.m[2][col] = result.m[3][col] * 0.5f;
    }

    return result;
}

void performScaling(Mat4* mat){
    vec3 corners[4] = {
        {-1.0f, -1.0f, 0.0f},
        {1.0f, -1.0f, 0.0f},
        {-1.0f, 1.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}
    };
    for(uint32 i = 0; i < 4; i++){
        corners[i] = vmul(*mat, corners[i]);
    }

    float maxX = AV_MAX(AV_MAX(corners[0].x, corners[1].x),AV_MAX(corners[2].x, corners[3].x));
    float minX = AV_MIN(AV_MIN(corners[0].x, corners[1].x),AV_MIN(corners[2].x, corners[3].x));

    float maxY = AV_MAX(AV_MAX(corners[0].y, corners[1].y),AV_MAX(corners[2].y, corners[3].y));
    float minY = AV_MIN(AV_MIN(corners[0].y, corners[1].y),AV_MIN(corners[2].y, corners[3].y));

    float xRange = maxX - minX;
    float yRange = maxY - minY;

    float scaleX = 2.0f / xRange;
    float scaleY = 2.0f / yRange;
    float scale = AV_MIN(scaleX, scaleY);

    float xOffset = -(minX + maxX) * 0.5f;
    float yOffset = -(minY + maxY) * 0.5f;  
    Mat4 scaling = {
        .m00 = scale,
        .m11 = scale,
        .m22 = 1.0f,
        .m33 = 1.0f,
        .m03 = xOffset * scale,
        .m13 = yOffset * scale,
    };
    
    
    *mat = mmul(scaling, *mat);
}

void constructProjectionMat(
    uint32 imageWidth,
    uint32 imageHeight,
    float projectionSurfaceWidth,
    float projectionSurfaceHeight,
    float projectionSurfaceRotation,
    float viewingDistance,
    float verticalOffset,
    float horizontalOffset,
    Mat4* result
) {
    if(
        viewingDistance <= 0.0f ||
        projectionSurfaceWidth <= 0.0f ||
        projectionSurfaceHeight <= 0.0f ||
        imageWidth == 0 ||
        imageHeight == 0
    ) {
        avError("Invalid projection parameters");

        *result = (Mat4){
            .m00 = 1.0f,
            .m11 = 1.0f,
            .m22 = 1.0f,
            .m33 = 1.0f
        };
        return;
    }

    vec3 viewpoint = {
        .x = horizontalOffset,
        .y = verticalOffset,
        .z = viewingDistance
    };

    vec3 direction = normalize(mul(viewpoint, -1.0f));
    vec3 right = normalize(cross(direction, (vec3){0.0f,1.0f,0.0f}));
    vec3 up = normalize(cross(right, direction));

    float angle = projectionSurfaceRotation * (M_PI / 180.0f);
    float c = cosf(angle);
    float s = sinf(angle);

    vec3 rotatedRight = add(mul(right, c), mul(up, s));
    vec3 rotatedUp = add(mul(right, -s), mul(up, c));

    float halfWidth = projectionSurfaceWidth * 0.5f;
    float halfHeight = projectionSurfaceHeight * 0.5f;
    
    float distance = sqrtf(
        viewpoint.x * viewpoint.x +
        viewpoint.y * viewpoint.y +
        viewpoint.z * viewpoint.z
    );

    vec3 imageRight = mul(rotatedRight, halfWidth);
    vec3 imageUp    = mul(rotatedUp, halfHeight);
    float sx = 2.0f / projectionSurfaceWidth;
    float sy = 2.0f / projectionSurfaceHeight;

    float vx = viewpoint.x;
    float vy = viewpoint.y;
    float vz = viewpoint.z;

    Mat4 H = {
        .m00 = sx * (vz * imageRight.x - vx * imageRight.z)/distance,
        .m10 = sy * (vz * imageRight.y - vy * imageRight.z)/distance,
        .m20 = 0.0f,
        .m30 = -imageRight.z/distance,

        .m01 = sx * (vz * imageUp.x - vx * imageUp.z)/distance,
        .m11 = sy * (vz * imageUp.y - vy * imageUp.z)/distance,
        .m21 = 0.0f,
        .m31 = -imageUp.z/distance,

        .m02 = 0.0f,
        .m12 = 0.0f,
        .m22 = 0.0f,
        .m32 = 0.0f,

        .m03 = 0.0f,
        .m13 = 0.0f,
        .m23 = 0.5f * vz/distance,
        .m33 = vz/distance
    };

    for(uint32 col = 0; col < 4; col++)
        H.m[2][col] = H.m[3][col] * 0.5f;
    performScaling(&H);
    *result = transpose(H);

}


#define CALIBRATION_SOCKET "/tmp/displayMapper.sock"


bool32 createCalibrationInput(CalibrationInput *input) {
    input->clientFd = -1;
    input->bufferLength = 0;

    input->serverFd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if(input->serverFd < 0)
        return false;

    struct sockaddr_un address = {
        .sun_family = AF_UNIX
    };

    strncpy(address.sun_path, CALIBRATION_SOCKET,
            sizeof(address.sun_path) - 1);

    unlink(CALIBRATION_SOCKET);

    if(bind(input->serverFd, (struct sockaddr *)&address,
            sizeof(address)) < 0) {
        close(input->serverFd);
        return false;
    }

    if(chmod(CALIBRATION_SOCKET, 0600) < 0) {
        close(input->serverFd);
        unlink(CALIBRATION_SOCKET);
        return false;
    }

    if(listen(input->serverFd, 4) < 0) {
        close(input->serverFd);
        unlink(CALIBRATION_SOCKET);
        return false;
    }

    return true;
}


static void applyCalibrationCommand(
    ProjectionConfig *config,
    const char *command
) {
    float a, b;

    if(sscanf(command, "surface %f %f", &a, &b) == 2) {
        if(a > 0.0f && b > 0.0f && isfinite(a) && isfinite(b)) {
            config->surfaceWidth = a;
            config->surfaceHeight = b;
        }
    }
    else if(sscanf(command, "angle %f", &a) == 1) {
        if(isfinite(a))
            config->angle = a;
    }
    else if(sscanf(command, "x %f", &a) == 1) {
        if(isfinite(a))
            config->x = a;
    }
    else if(sscanf(command, "y %f", &a) == 1) {
        if(isfinite(a))
            config->y = a;
    }
    else if(sscanf(command, "z %f", &a) == 1) {
        if(isfinite(a) && a > 0.0f)
            config->z = a;
    }else if(sscanf(command, "quit") == 0){
        config->running = false;
    }
}


void processCalibrationInput(
    CalibrationInput *input,
    ProjectionConfig *config
) {
    // Accept a new client if there isn't one already.
    if(input->clientFd < 0) {
        input->clientFd = accept4(
            input->serverFd, NULL, NULL, SOCK_NONBLOCK
        );

        if(input->clientFd < 0)
            return;
    }

    // Read any available data without blocking.
    ssize_t count = recv(
        input->clientFd,
        input->buffer + input->bufferLength,
        sizeof(input->buffer) - input->bufferLength - 1,
        0
    );

    if(count > 0) {
        input->bufferLength += (size_t)count;
        input->buffer[input->bufferLength] = '\0';

        char *newline = strchr(input->buffer, '\n');

        if(newline) {
            *newline = '\0';
            applyCalibrationCommand(config, input->buffer);

            close(input->clientFd);
            input->clientFd = -1;
            input->bufferLength = 0;
        }
    }
    else if(count == 0 || (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        // Client disconnected or an error occurred.
        if(input->bufferLength > 0) {
            input->buffer[input->bufferLength] = '\0';
            applyCalibrationCommand(config, input->buffer);
        }

        close(input->clientFd);
        input->clientFd = -1;
        input->bufferLength = 0;
    }
}


void destroyCalibrationInput(CalibrationInput *input) {
    if(input->clientFd >= 0)
        close(input->clientFd);

    if(input->serverFd >= 0)
        close(input->serverFd);

    unlink(CALIBRATION_SOCKET);
}