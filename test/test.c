#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>

int* shared_data = NULL;
pthread_mutex_t lock;

void* writer_thread(void* arg) {
  printf("Writer Thread: Acquiring lock.\n");
  pthread_mutex_lock(&lock);
  printf("Writer Thread: Lock Acquired.\n");
  *shared_data = 0; 
  *shared_data = 100;
  sleep(2);
  printf("Writer Thread: Releasing lock.\n");
  pthread_mutex_unlock(&lock);
  return NULL;
}

void* unsafe_thread(void* arg) {
  sleep(1);
  printf("Unsafe Thread: Accessing data WITHOUT lock.\n");
  int temp = *shared_data; 
  printf("Unsafe Thread: Read value %d\n", temp);
  return NULL;
}

int main() {
  pthread_t writer, unsafe;

  shared_data = (int*)malloc(sizeof(int));

  pthread_mutex_init(&lock, NULL);
  printf("Main Thread: Starting threads\n");
  pthread_create(&writer, NULL, writer_thread, NULL);
  pthread_create(&unsafe, NULL, unsafe_thread, NULL);

  pthread_join(writer, NULL);
  pthread_join(unsafe, NULL);

  printf("Main Thread: Final shared_data value: %d\n", *shared_data);
  pthread_mutex_destroy(&lock);
  free(shared_data);
  return 0;
}