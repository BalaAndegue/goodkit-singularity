#include "../../include/observer_adapter/types.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

struct StreamNode* create_stream_node(struct stream* stream) {
    struct StreamNode* node = (struct StreamNode*)malloc(sizeof(struct StreamNode));
    node->stream = stream;
    node->data_chunks = 0;
    node->stream_index = 1;
    node->data_finished = 0;
    node->next = NULL;
    pthread_mutex_init(&node->mutex, NULL);
    return node;
}
int insert_stream_node( Context* context, struct stream* stream) {
    struct StreamNode* node = create_stream_node(stream);
    //printf("[USERSPACE] insert_stream_node: stream node created properly %p\n", node);
    //struct StreamNode* current = NULL;
    //printf("[USERSPACE] insert_stream_node: current is null %p\n", current);

    if(context->streams == NULL){
        context->streams = node;
        return 0;
    }
    unsigned int index = context->streams->stream_index +1;
    node->stream_index = index;
    node->next = context->streams;
    context->streams = node;
    return 0;
   /*  unsigned int index = 1;
    if (head == NULL) {
        head = node;
        return 0;
    }
    while (current->next != NULL) {
        index++;
        current = current->next;
    }
    index++;
    node->stream_index = index;
    current->next = node;
    return 0; */
}
int delete_stream_node(Context* context, struct stream* stream) {
    struct StreamNode* current = context->streams;
    struct StreamNode* previous = NULL;
    while (current != NULL) {
        if (current->stream == stream) {
            if (previous == NULL) {
                context->streams = context->streams->next;
            } else {
                previous->next = current->next;
            }
            //free(current->stream);
            pthread_mutex_destroy(&current->mutex);
            free(current);
            return 0;
        }
        previous = current;
        current = current->next;
    }
    return -1;
}
struct StreamNode* get_stream_node(struct StreamNode* head, struct stream* stream) {
    struct StreamNode* current = head;
    //print all content of current
    //print current with %p
    //printf("[USERSPACE] get_stream_node: current: %p\n", current);
    while (current != NULL) {
        if (current->stream == stream) {
            //printf("[USERSPACE] get_stream_node: current: %p ! we found it \n", current);

            return current;
        }
        current = current->next;
    }
    //printf("[USERSPACE] get_stream_node: current: %p ! we didn't find it \n", current);
    return NULL;
}

struct StreamNode* get_stream_node_by_index(struct StreamNode* head, int index) {
    struct StreamNode* current = head;
    while (current != NULL) {
        if (current->stream_index == index) {
            return current;
        }
        current = current->next;
    }
    return NULL;
}

struct stream* get_stream_by_index(struct StreamNode* head, int index) {
    struct StreamNode* node = get_stream_node_by_index(head, index);
    if (node != NULL) {
        return node->stream;
    }
    return NULL;
}

struct stream* get_stream_by_name(struct StreamNode* head, char* name) {
    struct StreamNode* current = head;
    while (current != NULL) {
        if (strcmp(current->stream->name, name) == 0) {
            return current->stream;
        }
        current = current->next;
    }
    return NULL;
}


int get_last_index(struct StreamNode* head) {
    struct StreamNode* current = head;
    while (current->next != NULL) {
        current = current->next;
    }
    return current->stream_index;
}

unsigned int get_nb_streams(struct StreamNode* head) {
    struct StreamNode* current = head;
    int count = 0;
    while (current != NULL) {
        count++;
        current = current->next;
    }
    return count;
}

int get_stream_index(struct StreamNode* head, struct stream* stream) {
    struct StreamNode* current = head;
    while (current != NULL) {
        if (current->stream == stream) {
            return current->stream_index;
        }
        current = current->next;
    }
    return -1;
}

/*
implement these
struct stream_chunk_queue* create_stream_chunk_queue(struct stream_chunk* chunk);
int insert_stream_chunk_queue(struct stream_chunk_queue* head, struct stream_chunk* chunk);
int delete_stream_chunk_queue(struct stream_chunk_queue* head, struct stream_chunk* chunk);
struct stream_chunk* get_stream_chunk_queue(struct stream_chunk_queue* head, struct stream_chunk* chunk);
unsigned int get_nb_chunks(struct stream_chunk_queue* head);
*/

struct stream_chunk_queue* create_stream_chunk_queue(struct stream_chunk* chunk) {
    struct stream_chunk_queue* queue = (struct stream_chunk_queue*)malloc(sizeof(struct stream_chunk_queue));
    queue->chunk = chunk;
    queue->next = NULL;
    return queue;
}

int insert_stream_chunk_queue(struct stream_chunk_queue* head, struct stream_chunk* chunk) {
    struct stream_chunk_queue* current = head;
    struct stream_chunk_queue* node = create_stream_chunk_queue(chunk);
    while (current->next != NULL) {
        current = current->next;
    }
    current->next = node;
    return 0;
}

int delete_stream_chunk_queue(struct stream_chunk_queue* head, struct stream_chunk* chunk) {
    struct stream_chunk_queue* current = head;
    struct stream_chunk_queue* previous = NULL;
    while (current != NULL) {
        if (current->chunk == chunk) {
            if (previous == NULL) {
                head = current->next;
            } else {
                previous->next = current->next;
            }
            free(current);
            return 0;
        }
        previous = current;
        current = current->next;
    }
    return -1;
}

struct stream_chunk* get_stream_chunk_queue(struct stream_chunk_queue* head) {
    struct stream_chunk_queue* current = head;
    struct stream_chunk* chunk = NULL;
    while (current != NULL) {
        chunk = current->chunk;
        current = current->next;
        return chunk;
    }
    return NULL;
}

struct stream_chunk_queue *get_stream_chunk_queue_by_stream(struct stream_chunk_queue *head, struct stream *stream)
{
    struct stream_chunk_queue* current = head;
    while (current != NULL) {
        if (current->chunk->stream == stream) {
            return current;
        }
        current = current->next;
    }
    return NULL;
}
unsigned int get_nb_chunks(struct stream_chunk_queue *head)
{
    struct stream_chunk_queue* current = head;
    unsigned int count = 0;
    while (current != NULL) {
        count++;
        current = current->next;
    }
    return count;
}