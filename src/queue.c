/* queue.c: Concurrent Queue of Requests */

#include "smq/queue.h"
#include "smq/utils.h"

/**
 * Create queue structure.
 * @return  Newly allocated queue structure.
 **/
Queue * queue_create() {
    Queue *q = calloc(1, sizeof(Queue));
    if (!q) return NULL;

    q->head = NULL;
    q->tail = NULL;
    q->size = 0;
    q->running = true;

    // Initialize mutex and condition variable
    pthread_mutex_init(&q->mutex, NULL);
    pthread_cond_init(&q->cond, NULL);

    return q;
}

/**
 * Delete queue structure.
 * @param   q       Queue structure.
 **/
void queue_delete(Queue *q) {
    if (!q) {
        return;
    }
    
    // Free all remaining requests in queue
    Request *curr = q->head;
    while (curr) {
        Request *next = curr->next;
        request_delete(curr);
        curr = next;
    }
    
    // Destroy synchronization primitives
    pthread_mutex_destroy(&q->mutex);
    pthread_cond_destroy(&q->cond);
    
    free(q);
}

/**
 * Shutdown queue.
 * @param   q       Queue structure.
 **/
void queue_shutdown(Queue *q) {
    if (!q) return;

    pthread_mutex_lock(&q->mutex);
    q->running = false;
    pthread_cond_broadcast(&q->cond); // Wake up any waiting threads
    pthread_mutex_unlock(&q->mutex);
}

/**
 * Push message to the back of queue.
 * @param   q       Queue structure.
 * @param   r       Request structure.
 **/
void queue_push(Queue *q, Request *r) {
    pthread_mutex_lock(&q->mutex);

    if (!q->running) {
        pthread_mutex_unlock(&q->mutex);
        return;
    }

    r->next = NULL;
    if (q->tail) {
        q->tail->next = r;
    } else {
        q->head = r;
    }
    q->tail = r;
    q->size++;

    // Wake up one waiting consumer
    pthread_cond_signal(&q->cond);

    pthread_mutex_unlock(&q->mutex);
}

/**
 * Pop message from the front of queue (block until there is something to return).
 * @param   q       Queue structure.
 * @param   timeout How long to wait before re-checking condition (ms).
 * @return  Request structure.
 **/
Request * queue_pop(Queue *q, time_t timeout) {
    if (!q) return NULL;

    struct timespec ts;
    Request *r = NULL;

    pthread_mutex_lock(&q->mutex);

    while (q->running && q->size == 0) {
        if (timeout > 0) {
            compute_stoptime(ts, timeout);
            int rc = pthread_cond_timedwait(&q->cond, &q->mutex, &ts);
            if (rc == ETIMEDOUT) {
                pthread_mutex_unlock(&q->mutex);
                return NULL;
            }
        } else {
            pthread_cond_wait(&q->cond, &q->mutex);
        }
    }

    if (!q->running && q->size == 0) {
        pthread_mutex_unlock(&q->mutex);
        return NULL;
    }

    r = q->head;
    if (r) {
        q->head = r->next;
        if (!q->head)
            q->tail = NULL;
        q->size--;
    }

    pthread_mutex_unlock(&q->mutex);
    return r;
}

/* vim: set expandtab sts=4 sw=4 ts=8 ft=c: */