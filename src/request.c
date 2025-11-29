/* Request.c: Request structure */

#include "smq/request.h"
#include "smq/utils.h"

#include <stdlib.h>
#include <string.h>

#include <curl/curl.h>

/* Internal Structures */

typedef struct {
    char *       data;      // Response data string
    size_t       size;      // Response data length
} Response;

typedef struct {
    const char * data;      // Payload data string
    size_t       offset;    // Payload data offset
} Payload;

/* Internal Functions */

/**
 * Writer function: Copy data up to size*nmemb from ptr to userdata (Response).
 *
 * @param   ptr         Pointer to delivered data.
 * @param   size        Always 1.
 * @param   nmemb       Size of the delivered data.
 * @param   userdata    Pointer to user-provided Response structure.
 **/
size_t  request_writer(char *ptr, size_t size, size_t nmemb, void *userdata) {
  size_t realsize = size * nmemb; //total bytes in chunk
  Response *resp = (Response *)userdata; // cast user data

  // Error check
  if (!resp) {
    return 0;
  }

  //reallocate memory to hold existing data + new chunk + null terminator
  char *new_data = realloc(resp->data, resp->size + realsize + 1);
  if(!new_data) {
    return 0;
  }


  resp->data = new_data; // Update pointer to newly allocated buffer
  //copy the new data from ptr to the end of existing data
  memcpy(&(resp->data[resp->size]), ptr, realsize); 
  resp->size += realsize; //update total size
  resp->data[resp->size] = '\0';

  return realsize; // return number of bytes processed
}

/**
 * Reader function: Copy data up to size*nmemb from userdata (Payload) to ptr.
 *
 * @param   ptr         Pointer to data to deliver.
 * @param   size        Always 1.
 * @param   nmemb       Size of the data buffer.
 * @param   userdata    Pointer to user-provided Payload structure.
 **/
size_t  request_reader(char *ptr, size_t size, size_t nmemb, void *userdata) {
    Payload *payload = (Payload *)userdata;
    // Error check
    if (!payload || !payload->data) {
        return 0;
    }

    size_t buff_size = size * nmemb;
    size_t payload_len = strlen(payload->data);
    size_t remaining = payload_len - payload->offset; //total - already sent

    // determine how many bytes to copy in this call
    size_t copy;
    if (remaining < buff_size){
        copy = remaining; //copy only what's left
    }
    else {
        copy = buff_size; //fill the buffer
    }

    //If there is data to send, copy from payload into ptr
    if (copy > 0) { 
        memcpy(ptr, payload->data + payload->offset, copy);
        payload->offset += copy; //update offset, where next call will continue from
    }

    return copy;
}

/* Functions */

/**
 * Create Request structure.
 * @param   method      Request method string.
 * @param   uri         Request uri string.
 * @param   body        Request body string.
 * @return  Newly allocated Request structure.
 **/
Request * request_create(const char *method, const char *url, const char *body) {
    // Allocate and check memory for request structure
    Request *r = calloc(1, sizeof(Request));
    if (!r) {
        return NULL;
    }

    // Duplicate each provided string
    if (method) {
        r->method = strdup(method);
    } else {
        r->method = NULL;
    }

    if (url) {
        r->url = strdup(url);
    } else {
        r->url = NULL;
    }

    if (body) {
        r->body = strdup(body);
    } else {
        r->body = NULL;
    }

    return r;
}


/**
 * Delete Request structure.
 * @param   r           Request structure.
 **/
void request_delete(Request *r) {
    //Check if pointer is NULL
    if (!r) {
        return;
    }

    //Free all of the strings and request structure itself
    free(r->method);
    free(r->url);
    free(r->body);
    free(r);
}

/**
 * Perform HTTP request using libcurl.
 *
 *  1. Initialize curl.
 *  2. Set curl options.
 *  3. Perform curl.
 *  4. Cleanup curl.
 *
 * Note: this must support GET, PUT, and DELETE methods, and adjust options as
 * necessary to support these methods.
 *
 * @param   r           Request structure.
 * @param   timeout     Maximum total HTTP transaction time (in milliseconds).
 * @return  Body of HTTP response (NULL if error or timeout).
 **/
char * request_perform(Request *r, long timeout) {
    // Check if request is valid
    if(!r) {
        return NULL;
    }

    //Initialize response structure
    Response response = { .data = NULL, .size = 0};

    //Initialize and check libcurl interface
    CURL *curl = curl_easy_init();
    if (!curl) {
        return NULL;
    }

    curl_easy_setopt(curl, CURLOPT_URL, r->url); //set the url
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, timeout); //set the timeout
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L); //return error
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response); //pass response to the write callback
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, request_writer); //set callback function for received data

    // Handle specific HTTP methods
    if (streq(r->method, "PUT")) { //For sending data
        curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
        if (r->body) { //If there's data to send
            Payload payload = { .data = r->body, .offset = 0 };
            curl_easy_setopt(curl, CURLOPT_READFUNCTION, request_reader);
            curl_easy_setopt(curl, CURLOPT_READDATA, &payload);
            curl_easy_setopt(curl, CURLOPT_INFILESIZE, (long)strlen(r->body));

            CURLcode res = curl_easy_perform(curl); // Perform HTTP PUT
            curl_easy_cleanup(curl);

            // If curl failed
            if (res != CURLE_OK) {
                free(response.data);
                return NULL;
            }

            return response.data;
        }
    } else if (streq(r->method, "DELETE")) { //Handle Delete requests
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "DELETE");
    } 
    
    // Perform the HTTP request
    CURLcode res = curl_easy_perform(curl);
    curl_easy_cleanup(curl);

    //Error check
    if (res != CURLE_OK) {
        free(response.data);
        return NULL;
    }

    return response.data;  // Caller frees
}

/* vim: set expandtab sts=4 sw=4 ts=8 ft=c: */