#include "logging.h"

#include <AvUtils/avMath.h>
#include <AvUtils/avTypes.h>
#include <stdatomic.h>
#include <AvUtils/avThreading.h>
#include <AvUtils/threading/avConditionVariable.h>
#include <AvUtils/avMemory.h>
#include <AvUtils/avString.h>

#include "util/queues/mpmcQueue.h"
#include "util/platform.h"


typedef struct AvLogger {
    MpmcQueue queue;

    AvLogSink sinks[AV_MAX_SINKS];
    uint32 sinkCount;

    AvLogLevel level;
    AvAssertLevel assertLevel;

    bool8 running;
    bool8 initialized;

    AvThread logThread;
    AvMutex condMutex;
    AvConditionVariable cond;
} AvLogger;

static AvLogger logger;

#define ANSI_COLOR_RED		"\x1b[31m"
#define ANSI_COLOR_GREEN	"\x1b[32m"
#define ANSI_COLOR_YELLOW	"\x1b[33m"
#define ANSI_COLOR_BLUE		"\x1b[34m"
#define ANSI_COLOR_MAGENTA	"\x1b[35m"
#define ANSI_COLOR_CYAN		"\x1b[36m"
#define ANSI_COLOR_WHITE	"\x1b[36m"
#define ANSI_COLOR_RESET	"\x1b[00m"
#define COLOR "%s"

const char* AV_COLOR_RED =      "";
const char* AV_COLOR_GREEN =    "";
const char* AV_COLOR_YELLOW =   "";
const char* AV_COLOR_BLUE =     "";
const char* AV_COLOR_MAGENTA =  "";
const char* AV_COLOR_CYAN =     "";
const char* AV_COLOR_WHITE =    "";
const char* AV_COLOR_RESET =    "";

static bool8 queueInit(MpmcQueue* queue, uint32 size){
    void* buffer = avCallocate(size, sizeof(AvLogMessage), "");
    void* secBuffer = avCallocate(size, sizeof(uint32), "");
    size = nextPow2(size);
    mpmcInit(queue, size, sizeof(AvLogMessage), buffer, secBuffer);

    return true;
}

static bool8 queuePush(MpmcQueue* queue, const AvLogMessage* msg){
    return mpmcPush(queue, (void*)msg);
}

static bool32 queuePop(MpmcQueue* queue, AvLogMessage* out){
    return mpmcPop(queue, out);
}

static void dispatch(const AvLogMessage* msg){
    for(uint32 i = 0; i < logger.sinkCount; i++){
        logger.sinks[i].fn(msg, logger.sinks[i].userData);
    }
}

static double loggingStart = 0.0;

static int32 logThreadMain(byte* data, uint64 dataSize){
    (void) data;
    (void) dataSize;
    loggingStart = platformGetAbsoluteTime();
    AvLogMessage msg;
    while(logger.running){
        bool32 hadWork = false;
        while(queuePop(&logger.queue, &msg)){
            dispatch(&msg);
            hadWork = true;
        }
        if(!hadWork){
            avMutexLock(logger.condMutex);
            avConditionVariableWait(logger.cond, logger.condMutex);
            avMutexUnlock(logger.condMutex);
        }
    }

    while(queuePop(&logger.queue, &msg)){
        dispatch(&msg);
    }

    return 0;
}

bool8 avLogInit(const AvLogConfig* config){
    if(logger.initialized) return true;
    if((config->queueSize & (config->queueSize-1)) != 0){
        return false;
    }

    if(config->useColors){
        AV_COLOR_RED = ANSI_COLOR_RED;
		AV_COLOR_GREEN = ANSI_COLOR_GREEN;
		AV_COLOR_YELLOW = ANSI_COLOR_YELLOW;
		AV_COLOR_BLUE = ANSI_COLOR_BLUE;
		AV_COLOR_MAGENTA = ANSI_COLOR_MAGENTA;
		AV_COLOR_CYAN = ANSI_COLOR_CYAN;
		AV_COLOR_CYAN = ANSI_COLOR_WHITE;
		AV_COLOR_RESET = ANSI_COLOR_RESET;
    }else{
        AV_COLOR_RED = "";
		AV_COLOR_GREEN = "";
		AV_COLOR_YELLOW = "";
		AV_COLOR_BLUE = "";
		AV_COLOR_MAGENTA = "";
		AV_COLOR_CYAN = "";
		AV_COLOR_WHITE = "";
		AV_COLOR_RESET = "";
    }

    avMemset(&logger, 0, sizeof(AvLogger));

    if(!queueInit(&logger.queue, config->queueSize)){
        return false;
    }

    logger.level = AV_LOG_LEVEL_ALL,
    logger.assertLevel = AV_ASSERT_LEVEL_NORMAL,
    logger.running = true;
    logger.initialized = true;

    avMutexCreate(&logger.condMutex);
    avConditionVariableCreate(&logger.cond);

    avThreadCreate(logThreadMain, &logger.logThread);
    avThreadStart(NULL, 0, logger.logThread);
    platformSleep(1);
    return true;
}

void avLogShutdown(){
    if(!logger.initialized) return;
    logger.running = false;

    avMutexLock(logger.condMutex);
    avConditionVariableSignal(logger.cond);
    avMutexUnlock(logger.condMutex);

    avThreadJoin(logger.logThread);

    if(logger.queue.data){
        avFree(logger.queue.data);
        avFree(logger.queue.seq);
    }

    avThreadDestroy(logger.logThread);
    logger.initialized = false;
}

bool8 avLogAddSink(AvLogSinkFn fn, void* userData){
    if(logger.sinkCount >= AV_MAX_SINKS) return false;
    logger.sinks[logger.sinkCount++] = (AvLogSink){
        .fn = fn,
        .userData = userData,
    };
    return true;
}

#if defined(__has_builtin) && !defined(__ibmxl__)
#	if __has_builtin(__builtin_debugtrap)
#		define debug_break() __builtin_debugtrap()
#	elif __has_builtin(__debugbreak)
#		define debug_break() __debugbreak()
#	endif
#endif

// If not setup, try the old way.
#if !defined(debug_break)
#	if defined(__clang__) || defined(__gcc__)
/** @brief Causes a debug breakpoint to be hit. */
#		define debug_break() __builtin_trap()
#	elif defined(_MSC_VER)
#		include <intrin.h>
/** @brief Causes a debug breakpoint to be hit. */
#		define debug_break() __debugbreak()
#	else
// Fall back to x86/x86_64
#		define debug_break()  __asm__ volatile (" int3 ")
#	endif
#endif

#include <stdlib.h>

static void logInternal(AvResult result, uint64 line, const char* file, const char* func, const char* category, const char* fmt, va_list args){
    (void)func;
    if(!logger.initialized) return;
    // if(result == AV_SUCCESS){
    //     for(uint32 i = 0; i < 3; i++){
    //         debug_break();
    //     }
    // }
    AvLogMessage msg;
    avMemset(&msg, 0, sizeof(msg));
    msg.result = result;
    msg.line = line;
    msg.file = file;
    avStringPrintfToBuffer(msg.category, sizeof(msg.category), AV_CSTR("%s"), category);
    msg.category[sizeof(msg.category)-1] = 0;
    msg.timestamp = platformGetAbsoluteTime() - loggingStart;
    msg.threadId = avThreadGetID();

    avStringPrintfToBufferVA(msg.text, sizeof(msg.text), AV_CSTR(fmt), args);

    queuePush(&logger.queue, &msg);

    avMutexLock(logger.condMutex);
    avConditionVariableSignal(logger.cond);
    avMutexUnlock(logger.condMutex);

    if(result >= (AvResult)logger.assertLevel){
        avLogShutdown();
        abort();
        debug_break();
    }
}

void avLogV(AvResult result, uint64 line, const char* file, const char* func, const char* category, const char* fmt, va_list args){
    logInternal(result, line, file, func, category, fmt, args);
}

void avLogEx(AvResult result, uint64 line, const char* file, const char* func, const char* category, const char* fmt, ...){
    va_list args;
    va_start(args, fmt);
    logInternal(result, line, file, func, category, fmt, args);
    va_end(args);
}

void avAssertEx(bool32 assert, const char* expression, uint64 line,  const char* file, const char* func, const char* category, const char* fmt, ...){
    (void)expression;
    if(!assert) return;
    va_list args;
    va_start(args, fmt);
    logInternal(assert, line, file, func, category, fmt, args);
    va_end(args);
}

#include <stdio.h>

void avLogConsoleSink(const AvLogMessage* msg, void* userData) {
    (void)userData;



    const char* level =
        (msg->result & AV_ERROR) ? "ERROR" :
        (msg->result & AV_WARNING) ? "WARN" :
        (msg->result & AV_INFO) ? "INFO" :
        (msg->result & AV_DEBUG) ? "DEBUG" : "SUCCESS";

    const char* color =
        (msg->result & AV_ERROR) ? AV_COLOR_RED :
        (msg->result & AV_WARNING) ? AV_COLOR_YELLOW :
        (msg->result & AV_INFO) ? AV_COLOR_CYAN :
        (msg->result & AV_DEBUG) ? AV_COLOR_BLUE : AV_COLOR_GREEN;
    FILE* output = stdout;
    if(msg->result > AV_WARNING){
        output = stderr;
    }
    if(avCStringLength(msg->category)==0){
        fprintf(output, "["COLOR"%s"COLOR"] %.3g %s\n",
            color,
            level,
            AV_COLOR_RESET,
            msg->timestamp,
            msg->text
        );
    }else{
        fprintf(output, "["COLOR"%s"COLOR"] %.3g [%s] %s\n",
            color,
            level,
            AV_COLOR_RESET,
            msg->timestamp,
            msg->category,
            msg->text
        );
    }
}

void avLogFileSink(const AvLogMessage* msg, void* userData) {
    FILE* f = (FILE*)userData;
    if (!f) return;

    fprintf(f, "[%llu] [%s:%llu] %s\n",
        (unsigned long long)msg->timestamp,
        msg->file,
        (unsigned long long)msg->line,
        msg->text
    );

    fflush(f);
}

void avLogVulkan(
    const char* renderer,
    AvValidationLevel type,
    AvLogLevel level,
    const char* fmt,
    ...
) {
    (void)type;
    (void)level;
    va_list args;
    va_start(args, fmt);

    char buffer[1024];
    vsnprintf(buffer, sizeof(buffer), fmt, args);

    va_end(args);

    avLogEx(
        AV_DEBUG,
        0,
        __FILE__,
        __func__,
        renderer,
        "%s",
        buffer
    );
}