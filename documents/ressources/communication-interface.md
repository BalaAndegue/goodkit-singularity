# PROPOSED ARCHITECTURE

We will present (as it evolves) the architecture of the framework here. 
![Framework architecture](./observer_framework-Page-3.jpg)

This is the first version of the framework architecture. It shall evolve with the components that will be added to it. 

Here is a description of the different components : 

- We have an `ObserverModule`component, that manages the whole observation process for a given observer. That module is the one developped by the user. 
It is in charge of sending the requests and handling the observation data. 
- The next component is the `RequestManager`that is used by the ObserverModule. This package implements the request handling machinery. and uses the `RequestParserObserver` helper in order to route the request to the correct probe. The request is structured in a specific way that will help the framework to route it. The request structure is presented in the next section.
-  The `GuestObsProbeManager` and the `VMMProbeManager` are  responsible of instanciating and destroying the probes respectively in the guest observer and in the VMM. 
- The `Probe` components are specialized components in charge of performing actions on specific observables. We can have a probe for anything that can be observed.
- The `GuestObserverProbe` and `VMMObserverProbe` are not components but are *interfaces* They are used to guarantee the flexibility in probe management. 
- In the case that the probe is not in the guest observer, The `TransportFrontend` and `TransportBackend` will be used to tranfer the requests for handling. The transport method is not predefined and depends on the environment the observer is being executed in.
- The `TransportController` is used in order to register the probes in the VMM such that they can get notified when a request is caught. This is used by the transport method in order to notify the users.  

We will add other components later on, for Probe management, resource limitation, security etc. 

# ABOUT COMMUNICATION INTERFACE

## THE OBSERVER INTERFACE

### THE DATA STRUCTURES
The main objective is to relieve the observer developer of the burden of manipulating the communication channels. 

Here is a communication interface that will be in charge of handling the whole communication between the defferent ends of the observation flow. 

Assuming the observer will be developped in the C language, this interface follows the C Standard. 

**Note** : We omit configuration functions there and we just consider the functions that are directly used in the communication process.

**1. The request structure**
```C
struct Request {
    unsigned int req_type; // Represents the request type
    unsigned int req_id; //This is the request index for single identification
    void* payload; // The payload of the request if any
    unsigned int payload_size; /* The size of the payload. this field is 
    ignored when no payload is specified*/
}
```
This structure will be used to send the requests to the probes.

The request type is a 32 bits number that will be routed to the corresponding end. In order to know where the request should be sent (since probes might be to different places). Here are the bits usage for that field :

- **unused** (31:17) : Reserved
- **The probe location** (16) : This represents the probe location (VMM, guest Observer)
- **Probe type** (15:8) : This is the probe type id. This number is unique for each probe type.
- **request type** (8:0) : represents the actual request type as known for the corresponding probe.

A request type might be built like this : 
```C
#define REQ_GET_CR3_REGITER OBSERVER_PROBE_LOCATION_VMM|OBS_PROBE_TYPE_REGISTERS|1
```

**2. The response structure**

```C
struct Response {
    unsigned int req_type; // Represents the request type
    unsigned int req_id; //This is the request index for single identification
    void* payload; /*Payload sent from the probe that should be casted to 
    the required type before processing.*/
    unsigned int size; //The size of the above payload.
}
```

**3. The stream structure**

Some requests needs to get data  as streams, that are going to be listened for a given duration, or a given number of elements to be gathered. This structure reprensents a stream : 

```C
struct Stream {
    char[255] name; // The name of the stream
    bool is_time; // This field tells whether it is a time related stream or not
    union {
        unsigned int duration; //This is the stream duration in miliseconds
        unsigned int reads; //This is the number of reads before stream ending
    }
    unsigned int take; /*This represents the number of elements to be gathered 
    in one stream listening*/
    unsigned int status; /*This field is used to get the status of
     the stream : created, ready, closed*/
}
```

A stream can have three states : 
- `CREATED` : The stream has been created but is not yet ready to be read
- `READY` : The stream is ready to be listened to
- `CLOSED` : The stream is closed and no one can listen to it anymore.

### THE FUNCTIONS

```C
int send_request(Request* request, Response* response);
```
This function sends a synchronous request to the probe, and the response is filled in the response parameter. The function returns the status of the operation : 
- 0 if things went well
- -1 if there was an error 

```C
int start_stream_request(Request* request, unsigned int duration, 
                        unsigned int reads, Stream* stream);
```
This functions creates a stream request and returns a stream that can be listened to. 
we have the following arguments : 
- *Request* : That represents the request to be executed;
- *duration* :The duration that the stream should be listened to before ending.
- *reads* : The number of times that we listen to the stream before ending. 

The stream is returned via the stream parameter. 

NB: The *reads* argument is ignored if the duration is different from zero because the stream is either a time based stream or a round based stream. 
NB 2 : Set both *duration* and *reads* to zero to get an unbounded stream. The counterpart of doing this is that the developper will need to end the stream manually.

```C
int listen_to_stream(Stream* stream, void* payload, unsigned int count);
```
This is a blocking function that listens to the stream in order to get the payload. 
The payload corresponds to an arrow of *take* elements at maximum. 
The count variable gives the actual number of elements in the payload array.

The status can have three values : 
- 1 : The stream can still be read to get data
- 0 : The stream ended without error
- -1 : The stream ended because of an error
- 

```C
int end_stream_request(Stream* stream);
```
This function ends the stream such that we can no longer listen to it. it also frees the pointer. 


## THE VMM INTERFACE

Since some probes are in the VMM, the Observer might need to request them to do some actions.
In order to handle these requests, the `Request` and `Response` structures are the same as in the Observer. 
The `Stream` is not needed there because it will be implemented at the guest side  **transporter** level.

**Main functions of the Transporter Controller in the VMM**
The transporter Controller in the VMM will have the following functions : 

```C
register_probe(ObserverProbe* probe, unsigned int PROBE_ID) 
/*register probes to the transporter for them to get the events to handle. 
This can be done in a HashMap*/
```
This function is called at startup, when the resources for the observer are being provisionned.
```C
unregister_probe(ObserverProbe* probe, unsigned int PROBE_ID)  
//unregister probes to the transporter
```
This function is called at the end of the observation period, when the observer is about to be shutdown.

```C
Response* response request_dispatch(Request* request).  
/*use the internal data structure to determine which probe handler to call 
by looking at the request type. */
```
This function should be called in the transporter once the request hast been read from the guest. 

**Interface of the Observer Probe to be presented to the transporter Controller**
```C
Response* response handle_request(Request* request). 
 //send observer to guest using the observer specific handler. 
```
This function is called by the Transporter controller in the VMM in order to trigger the request handling on the probes when we get the requests from the transporter. 

# WORKFLOW DIAGRAMS

We are now going to present two workflow diagrams that depicts how requests are handled

## REQUEST WORKFLOW
![Request workflow](./observer_framework-vm%20exit%20example.jpg)

This flow represents the request workflow, as initiated by the observer itself. We have only presented the workflow that goes to the VMM because for brevity since the other path looks similar.

## REQUEST STREAM WORKFLOW
![Stream workflow](./observer_framework-stream.jpg)

A stream is different from a standard request in the fact that result are meant to be gathered over time. either with a duration or a number of reads condition. The `listen_to_stream` function reads a memory region in order to get data.
