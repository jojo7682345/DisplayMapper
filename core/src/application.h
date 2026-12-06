#pragma once

#include <AvUtils/avTypes.h>


typedef struct Mat4 {
    union {
        float m[4][4];
        struct {
            float m00;
            float m01;
            float m02;
            float m03;
            float m10;
            float m11;
            float m12;
            float m13;
            float m20;
            float m21;
            float m22;
            float m23;
            float m30;
            float m31;
            float m32;
            float m33;
        };
    };
}Mat4;

typedef struct vec3 {
    union {
        struct {
            float x;
            float y;
            float z;
        };
        float m[3];
    };
} vec3;

void constructProjectionMatrix(
    float projectionSurfaceWidth,
    float projectionSurfaceHeight,
    float projectionSurfaceRotation,
    float viewingDistance,
    float verticalOffset,
    float horizontalOffset,
    vec3 points[4]
);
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
);


typedef struct ProjectionConfig {
    float surfaceWidth;
    float surfaceHeight;

    float angle;
    float x;
    float y;
    float z;
    bool32 running;
} ProjectionConfig;

#define CALIBRATION_BUFFER_SIZE 256

typedef struct CalibrationInput {
    int serverFd;
    int clientFd;

    char buffer[CALIBRATION_BUFFER_SIZE];
    uint64 bufferLength;
} CalibrationInput;

bool32 createCalibrationInput(CalibrationInput *input);


static void applyCalibrationCommand(
    ProjectionConfig *config,
    const char *command
);


void processCalibrationInput(
    CalibrationInput *input,
    ProjectionConfig *config
);


void destroyCalibrationInput(CalibrationInput *input);
