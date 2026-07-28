#include "../../include/linux_platform/obs_ioctl.h"
#include <stdio.h>


int send_request(int fd, void* data) {
    return ioctl(fd, OBSERVER_TRANSPORTER_IOCTL_REQUEST, data);
}

int send_stream_request(int fd, struct stream* stream, struct request* request) {
    struct stream_request_ioctl sri;
    sri.stream = stream;
    sri.request = request;
    return ioctl(fd, OBSERVER_TRANSPORTER_IOCTL_START_STREAM, &sri);
}

int send_end_stream_request(int fd, char* name) {
    printf("[USERSPACE] Sending end stream request\n");
    return ioctl(fd, OBSERVER_TRANSPORTER_IOCTL_END_STREAM, name);
}

int set_stream_status(int fd, unsigned int stream_id, unsigned int status)
{
    
    unsigned int stream_status = (stream_id << 16) | status;
    return ioctl(fd, OBSERVER_TRANSPORTER_IOCTL_SET_STATUS, stream_status);
}

unsigned int parse_request_status(unsigned int status)
{
    return status & 0x0000FFFF;
}

unsigned int parse_probe_request_status(unsigned int status) {
    return (status & 0xFFFF0000) >> 16;
}

void print_request_status(unsigned int status) {
    unsigned int probe_status = parse_probe_request_status(status);
    unsigned int request_status = parse_request_status(status);
    printf("Probe status : %d\n", probe_status);
    printf("Request status : %d\n", request_status);

    //TODO have a list of possible status for requests. and each probe manages its list of status which is available in the probe documentation

}