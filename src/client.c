/* client.c: Simple Request Queue Client */

#include "smq/client.h"

/* Internal Prototypes */

void * smq_pusher(void *);
void * smq_puller(void *);

/* External Functions */

/**
 * Create Simple Request Queue with specified name, host, and port.
 *
 * - Initialize values.
 * - Create internal queues.
 * - Create pusher and puller threads.
 *
 * @param   name        Name of client's queue.
 * @param   host        Address of server.
 * @param   port        Port of server.
 * @return  Newly allocated Simple Request Queue structure.
 **/
SMQ * smq_create(const char *name, const char *host, const char *port) {
    if (!name || !host || !port) {
        return NULL;
    }
    
    SMQ *smq = calloc(1, sizeof(SMQ));
    if (!smq) {
        return NULL;
    }
    
    // Copy name and server URL
    snprintf(smq->name, sizeof(smq->name), "%s", name);
    snprintf(smq->server_url, sizeof(smq->server_url), "%s:%s", host, port);
    
    // Set default timeout (1 second)
    smq->timeout = 1000;

    // Create internal queues
    smq->outgoing = queue_create();
    smq->incoming = queue_create();
    
    if (!smq->outgoing || !smq->incoming) {
        queue_delete(smq->outgoing);
        queue_delete(smq->incoming);
        free(smq);
        return NULL;
    }
    
    // Set running flag
    smq->running = true;

    // Initialize mutex for running flag
    pthread_mutex_init(&smq->lock, NULL);
    
    // Create pusher thread
    if (pthread_create(&smq->pusher, NULL, smq_pusher, smq) != 0) {
        queue_delete(smq->outgoing);
        queue_delete(smq->incoming);
        pthread_mutex_destroy(&smq->lock);
        free(smq);
        return NULL;
    }
    
    // Create puller thread
    if (pthread_create(&smq->puller, NULL, smq_puller, smq) != 0) {
        pthread_mutex_lock(&smq->lock);
        smq->running = false;
        pthread_mutex_unlock(&smq->lock);
        queue_shutdown(smq->outgoing);
        queue_shutdown(smq->incoming);
        pthread_join(smq->pusher, NULL);
        queue_delete(smq->outgoing);
        queue_delete(smq->incoming);
        pthread_mutex_destroy(&smq->lock);
        free(smq);
        return NULL;
    }
    
    return smq;
}

/**
 * Delete Simple Request Queue structure (and internal resources).
 * @param   smq     Simple Request Queue structure.
 **/
void smq_delete(SMQ *smq) {
    if (!smq) {
        return;
    }
    
    smq_shutdown(smq);
    
    queue_delete(smq->outgoing);
    queue_delete(smq->incoming);
    
    pthread_mutex_destroy(&smq->lock);
    
    free(smq);
}

/**
 * Publish one message to topic (by placing new Request in outgoing queue).
 * @param   smq     Simple Request Queue structure.
 * @param   topic   Topic to publish to.
 * @param   body    Request body to publish.
 **/
void smq_publish(SMQ *smq, const char *topic, const char *body) {
    if (!smq || !topic || !body) {
        return;
    }
    
    // Create URL
    char url[BUFSIZ];
    snprintf(url, sizeof(url), "http://%s/topic/%s", smq->server_url, topic);
    
    // Create request
    Request *r = request_create("PUT", url, body);
    if (!r) {
        return;
    }
    
    // Push to outgoing queue
    queue_push(smq->outgoing, r);
}

/**
 * Retrieve one message (by taking a Request from incoming queue).
 *
 * Note: if the SMQ is not longer running, this will return NULL.
 *
 * @param   smq     Simple Request Queue structure.
 * @return  Newly allocated message body (must be freed).
 **/
char * smq_retrieve(SMQ *smq) {
    if (!smq) {
        return NULL;
    }
    
    // Pop from incoming queue with timeout
    Request *r = queue_pop(smq->incoming, smq->timeout);
    if (!r) {
        return NULL;
    }
    
    // Extract body
    char *body = NULL;
    if (r->body && strlen(r->body) > 0) {
        // Check if response is an error message
        if (strncmp(r->body, "There is no queue named:", 24) == 0) {
            // Queue error - return NULL
            body = NULL;
        } else {
            // Valid message
            body = strdup(r->body);
        }
    }

    request_delete(r);
    
    return body;
}

/**
 * Subscribe to specified topic.
 * @param   smq     Simple Request Queue structure.
 * @param   topic   Topic string to subscribe to.
 **/
void smq_subscribe(SMQ *smq, const char *topic) {
    if (!smq || !topic) {
        return;
    }
    
    // Create URL
    char url[BUFSIZ];
    snprintf(url, sizeof(url), "http://%s/subscription/%s/%s", smq->server_url, smq->name, topic);
    
    // Create request (no body3 needed for subscribe)
    Request *r = request_create("PUT", url, "");
    if (!r) {
        return;
    }
    
    // Push to outgoing queue
    queue_push(smq->outgoing, r);
}

/**
 * Unubscribe to specified topic.
 * @param   smq     Simple Request Queue structure.
 * @param   topic   Topic string to unsubscribe from.
 **/
void smq_unsubscribe(SMQ *smq, const char *topic) {
    if (!smq || !topic) {
        return;
    }
    
    // Create URL
    char url[BUFSIZ];
    snprintf(url, sizeof(url), "http://%s/subscription/%s/%s", smq->server_url, smq->name, topic);
    
    // Create request
    Request *r = request_create("DELETE", url, "");
    if (!r) {
        return;
    }
    
    // Push to outgoing queue
    queue_push(smq->outgoing, r);
}

/**
 * Shutdown the Simple Request Queue by:
 *
 * 1. Shutting down the internal queues.
 * 2. Setting the internal running attribute.
 * 3. Joining internal threads.
 *
 * @param   smq      Simple Request Queue structure.
 */
void smq_shutdown(SMQ *smq) {
    if (!smq) {
        return;
    }
    
    // Set running to false
    pthread_mutex_lock(&smq->lock);
    smq->running = false;
    pthread_mutex_unlock(&smq->lock);
    
    // Shutdown queues to wake up threads
    queue_shutdown(smq->outgoing);
    queue_shutdown(smq->incoming);
    
    // Join threads
    pthread_join(smq->pusher, NULL);
    pthread_join(smq->puller, NULL);
}

/**
 * Returns whether or not the Simple Request Queue is running.
 * @param   smq     Simple Request Queue structure.
 **/
bool smq_running(SMQ *smq) {
    if (!smq) {
        return false;
    }
    
    pthread_mutex_lock(&smq->lock);
    bool running = smq->running;
    pthread_mutex_unlock(&smq->lock);
    
    return running;
}

/* Internal Functions */

/**
 * Pusher thread takes messages from outgoing queue and sends them to server.
 **/
void * smq_pusher(void *arg) {
    SMQ *smq = (SMQ *)arg;
    if (!smq) {
        return NULL;
    }
    
    while (smq_running(smq)) {
        // Pop from outgoing queue with timeout
        Request *r = queue_pop(smq->outgoing, 100);
        if (!r) {
            continue;
        }
        
        // Perform HTTP request
        char *response = request_perform(r, smq->timeout);
        
        // Process response
        if (response) {
            // Check for error responses
            if (strncmp(response, "There is no queue named:", 24) == 0) {
                // Queue error for subscribe/unsubscribe
            } else if (strncmp(response, "There are no subscribers for topic:", 34) == 0) {
                // Publish error - no subscribers
            }
            
            free(response);
        }
        
        // Delete request
        request_delete(r);
    }
    
    return NULL;
}

/**
 * Puller thread requests new messages from server and then puts them in
 * incoming queue.
 **/
void * smq_puller(void *arg) {
    SMQ *smq = (SMQ *)arg;
    if (!smq) {
        return NULL;
    }
    
    while (smq_running(smq)) {
        // Create retrieve request
        char url[BUFSIZ];
        snprintf(url, sizeof(url), "http://%s/queue/%s", smq->server_url, smq->name);
        
        Request *r = request_create("GET", url, "");
        if (!r) {
            usleep(100000);
            continue;
        }
        
        // Perform HTTP request
        char *response = request_perform(r, smq->timeout);
        
        // If we got a response, check if it's a valid message
        if (response && strlen(response) > 0) {
            if (strncmp(response, "There is no queue named:", 24) != 0) {
                // This is a valid message body, enqueue it
                Request *msg = request_create("GET", url, response);
                if (msg) {
                    queue_push(smq->incoming, msg);
                }
            }            
            free(response);
        }
        
        request_delete(r);

        usleep(100000);
    }
    
    return NULL;
}

/* vim: set expandtab sts=4 sw=4 ts=8 ft=c: */