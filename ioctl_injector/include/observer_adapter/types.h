#ifndef TYPES_H
#define TYPES_H

#include <pthread.h>
typedef enum {
    //Running on linux
    PLATFORM_LINUX,
    //Running on windows 32 bits
    PLATFORM_WINDOWS_32,
    //Running on windows 64 bits
    PLATFORM_WINDOWS_64,
    //Running on mac
    PLATFORM_MAC,
    //Running on unix
    PLATFORM_UNIX,
    //Running on intel SGX enclave
    PLATFORM_SGX,
    //Running on an unknown platform
    PLATFORM_UNKNOWN
} Platform;

enum {
	STREAM_STATUS_CREATED = 0,
	STREAM_STATUS_WAITING = 1,
	STREAM_STATUS_READY = 2,
	STREAM_STATUS_CLOSED = 3,
};

#define STREAM_NAME_SIZE 255

struct request {
    unsigned int req_type; // Represents the request type
    unsigned int req_id; // This is the request index for single identification
    char* payload ; // The payload of the request if any
    unsigned int payload_size; // The size of the payload. this field is ignored when no payload is specified
};

struct stream {
    char name[STREAM_NAME_SIZE]; // The name of the stream
    unsigned int  is_time; // This field tells whether it is a time related stream or not
    union {
        unsigned int  duration; //This is the stream duration in miliseconds
        int reads; //This is the number of reads before stream ending
    };
    unsigned int  take; //This represents the number of elements to be gathered in one stream listening
    unsigned int  size; //This is the size of the elements to be gathered
    unsigned int  status; //This field is used to get the status of the stream : created, ready, closed
};

struct stream_chunk {
    void* data;
    struct stream* stream;
    unsigned int data_index; //-1 means that
};

//define a stream chunk queue in order to process the data in a thread
struct stream_chunk_queue {
    struct stream_chunk* chunk;
    struct stream_chunk_queue* next;
};

struct stream_chunk_queue* create_stream_chunk_queue(struct stream_chunk* chunk);
int insert_stream_chunk_queue(struct stream_chunk_queue* head, struct stream_chunk* chunk);
int delete_stream_chunk_queue(struct stream_chunk_queue* head, struct stream_chunk* chunk);
struct stream_chunk* get_stream_chunk_queue(struct stream_chunk_queue* head);
struct stream_chunk_queue* get_stream_chunk_queue_by_stream(struct stream_chunk_queue* head, struct stream* stream);
unsigned int get_nb_chunks(struct stream_chunk_queue* head);



struct StreamNode {
    struct stream* stream;
    int data_chunks; //This field is used to know if the stream has been handled or not
    int stream_index; //This field is used to know the index of the stream
    int data_finished;
    struct StreamNode* next;
    pthread_mutex_t mutex;
    
};

//TODO add akk the callbacks fields to the context struct and init them in the init context of each platform
//TODO implemen the other modules that concerns probe don't forget to design them first though they are already.
// Context struct

typedef struct {
    //This is the platform that we are running on
    Platform platform;
    //Number of streams to be used in total
    unsigned int total_streams;
    // specific data for the platform
    void* platform_data;
    //The streams to be used
    struct StreamNode* streams;
    //struct stream_chunk_queue* stream_chunk_queue;
    /**
     * Sends a request to the platform using the specified context, request, and response objects.
     *
     * @param context   The context object associated with the request.
     * @param req       The request object to be sent.
     * @param response  The response object to store the response received from the Linux platform.
     * @return          Returns an integer value indicating the status of the request. A non-zero value indicates an error occurred.
     */    
    int (*send_request)(void* context, struct request* req, void** response);
    /**
     * Starts a stream request to the platform using the specified context, stream, request, and callback objects.
     *
     * @param context   The context object associated with the stream request.
     * @param stream    The stream object to be used for the stream request.
     * @param req       The request object to be sent.
     * @param callback  The callback function to be called when a response is received.
     * @return          Returns an integer value indicating the status of the stream request. A non-zero value indicates an error occurred.
     */
    int (*start_stream_request)(void* context, struct stream* stream, struct request* req, int (*callback)(void*));
    
    /**
     * Ends a stream request in the platform.
     *
     * This function is responsible for ending a stream request identified by the given stream ID.
     *
     * @param context A pointer to the context associated with the stream request.
     * @param stream_id The ID of the stream request to be ended.
     * @return Returns an integer value indicating the success or failure of the operation.
     */
    int (*stop_stream_request)(void* context, struct stream* stream);
} Context;


//create a new streamnode
struct StreamNode* create_stream_node(struct stream* stream);
//insert the stream node in the list
int insert_stream_node( Context* context,  struct stream* stream);
//delete the stream node from the list
int delete_stream_node( Context* context , struct stream* stream);
//get the stream node from the list
struct StreamNode* get_stream_node(struct StreamNode* head, struct stream* stream);
//get a stream by index
struct stream* get_stream_by_index(struct StreamNode* head, int index);
//get stream by name
struct stream* get_stream_by_name(struct StreamNode* head, char* name);
//get the last index in stream node
int get_last_index(struct StreamNode* head);
//get number of streams
unsigned int get_nb_streams(struct StreamNode* head);

//get stream index
int get_stream_index(struct StreamNode* head, struct stream* stream);
#endif // TYPES_H