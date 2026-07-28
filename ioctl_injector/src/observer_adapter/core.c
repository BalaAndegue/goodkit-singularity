#include "../../include/observer_adapter/core.h"
#include "../../include/linux_platform/linux_wrapper_transporter.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

Platform check_platform() {
    // Implementation to determine the platform
    // You can use preprocessor directives or system calls to get the platform information
    
    #ifdef _WIN32
        return PLATFORM_WINDOWS_32;
    #elif _WIN64
        return PLATFORM_WINDOWS_64;
    #elif __linux__
        return PLATFORM_LINUX;
    #elif __APPLE__
        return PLATFORM_MAC;
    #else
        return PLATFORM_UNKNOWN;
    #endif
}


int init_context(Context **context_1, unsigned int nb_streams)
{
    int ret = 0;
    Platform platform = check_platform();
    Context* context = (Context*)malloc(sizeof(Context));
    context->platform = platform;
    context->total_streams = nb_streams;
    context->streams = NULL;
    switch (platform)
    {
        case PLATFORM_WINDOWS_32:
        case PLATFORM_WINDOWS_64:
        case PLATFORM_MAC:
        case PLATFORM_UNIX:
        case PLATFORM_SGX:
        case PLATFORM_LINUX:
            printf("Running on a Linux environment\n");
            ret = initLinuxContext(context);
            if (ret < 0) {
                printf("Error initializing Linux context\n");
                goto out_err;
            }
            break;
        
        default:
            printf("Unknown platform\n");
            ret = -2; //TODO create errors in a header file and include them here
            goto out_err;
            break;
    }
    *context_1 = context;
    return ret;
out_err:
    free(context);
    return ret;
}

int destroy_context(Context *context)
{
    int ret = 0;
    switch (context->platform)
    {
        case PLATFORM_WINDOWS_32:
        case PLATFORM_WINDOWS_64:
        case PLATFORM_MAC:
        case PLATFORM_UNIX:
        case PLATFORM_SGX:
        case PLATFORM_LINUX:
            //printf("Running on a Linux environment\n");
            ret = destroyLinuxContext(context);
            if (ret < 0) {
                printf("Error destroying Linux context\n");
                goto out_err;
            }
            break;
        
        default:
            printf("Unknown platform\n");
            ret = -2; //TODO create errors in a header file and include them here
            goto out_err;
            break;
    }
    return ret;
out_err:
    free(context);
    return ret;
}

int init_stream(Context* context,struct stream* stream, char* name, unsigned int is_time, unsigned int duration, unsigned int reads,unsigned int take, unsigned int size) {
    if(context->total_streams <= get_nb_streams(context->streams)) {
        return -1;
    }
    stream->is_time = is_time;
    if (is_time) {
        stream->duration = duration;
    } else {
        stream->reads = reads;
    }
    stream->size = size;
    stream->take = take;
    stream->status = STREAM_STATUS_CREATED;
    strcpy(stream->name, name);
    //add the stream to the list
    insert_stream_node(context,stream);
    return 0;
}


