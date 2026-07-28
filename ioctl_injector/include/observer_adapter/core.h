#ifndef OBSERVER_CORE_H
#define OBSERVER_CORE_H

#include <stdbool.h>
#include "../linux_platform/linux_wrapper_transporter.h"
#include "types.h"
// Enum to represent the platform


// Macro helpers to check the platform
#define isLinux(platform) (platform == PLATFORM_LINUX)
#define isSGX(platform) (platform == PLATFORM_SGX)

// Function to create a context
int init_context(Context** context, unsigned int nb_streams);
// Function to destroy a context
int destroy_context(Context* context);
// Function to check the platform
Platform check_platform();


//function that inits a stream
int init_stream(Context* context,struct stream* stream, char* name, unsigned int is_time, unsigned int duration, unsigned int reads,unsigned int take, unsigned int size);

#endif /* OBSERVER_CORE_H */