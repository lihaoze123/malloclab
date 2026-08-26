/*
 * mm-naive.c - The fastest, least memory-efficient malloc package.
 *
 * In this naive approach, a block is allocated by simply incrementing
 * the brk pointer.  A block is pure payload. There are no headers or
 * footers.  Blocks are never coalesced or reused. Realloc is
 * implemented directly using mm_malloc and mm_free.
 *
 * NOTE TO STUDENTS: Replace this header comment with your own header
 * comment that gives a high level description of your solution.
 */
#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "memlib.h"
#include "mm.h"

#ifdef ENABLE_LOGGING
#include "log.h"
#ifndef LOG_LEVEL
#define LOG_LEVEL LOG_DEBUG
#endif
#else
/* Keep the submitted mm.c self-contained when the vendored logger is absent. */
#define log_error(...) ((void)0)
#define log_warn(...) ((void)0)
#define log_info(...) ((void)0)
#define log_debug(...) ((void)0)
#define log_trace(...) ((void)0)
#endif

/*********************************************************
 * NOTE TO STUDENTS: Before you do anything else, please
 * provide your team information in the following struct.
 ********************************************************/
team_t team = {
    /* Team name */
    "ateam",
    /* First member's full name */
    "Harry Bovik",
    /* First member's email address */
    "bovik@cs.cmu.edu",
    /* Second member's full name (leave blank if none) */
    "",
    /* Second member's email address (leave blank if none) */
    ""};

/* single word (4) or double word (8) alignment */
#define ALIGNMENT 8

/* rounds up to the nearest multiple of ALIGNMENT */
#define ALIGN(size) (((size) + (ALIGNMENT - 1)) & ~0x7)

#define SIZE_T_SIZE (ALIGN(sizeof(size_t)))

#define WSIZE 4
#define DSIZE 8
#define CHUNKSIZE (1 << 12)
#define MIN_BLOCK_SIZE ALIGN(DSIZE + 2 * sizeof(void *))

#define MAX(x, y)                                                              \
  ({                                                                           \
    typeof(x) _x = (x);                                                        \
    typeof(y) _y = (y);                                                        \
    _x > _y ? _x : _y;                                                         \
  })
#define MIN(x, y)                                                              \
  ({                                                                           \
    typeof(x) _x = (x);                                                        \
    typeof(y) _y = (y);                                                        \
    _x < _y ? _x : _y;                                                         \
  })

/* Pack a size and allocated bit into a word */
#define PACK(size, alloc) ((size) | (alloc))

/* Read and write a word at address p */
#define GET(p) (*(uint32_t *)(p))
#define PUT(p, val) (*(uint32_t *)(p)) = (val)

/* Read the size and allocated fields from address p */
#define GET_SIZE(p) (GET(p) & ~0x7)
#define GET_ALLOC(p) (GET(p) & 0x1)

/* Set the size and allocated fields from address p */
#define SET_SIZE(p, size)                                                      \
  do {                                                                         \
    PUT(p, PACK(size, GET_ALLOC(p)));                                          \
  } while (0)
#define SET_ALLOC(p, alloc)                                                    \
  do {                                                                         \
    PUT(p, PACK(GET_SIZE(p), alloc));                                          \
  } while (0)

/* Given block ptr bp, compute size and allocated bit of the block  */
#define GET_BLK_SIZE(bp) (GET_SIZE(HDRP(bp)))
#define GET_BLK_ALLOC(bp) (GET_ALLOC(HDRP(bp)))

/* Given block ptr bp, compute address of its header and footer  */
#define HDRP(bp) ((char *)(bp) - WSIZE)
#define FTRP(bp) ((char *)(bp) + GET_SIZE(HDRP(bp)) - DSIZE)

/* The payload of each free block stores its next and previous list links. */
#define NEXT_FREEP(bp) (*(void **)(bp))
#define PREV_FREEP(bp) (*(void **)((char *)(bp) + sizeof(void *)))

/* Given block ptr bp, compute address of its next and previous blocks  */
#define NEXT_BLKP(bp) ((char *)(bp) + GET_SIZE(((char *)(bp) - WSIZE)))
#define PREV_BLKP(bp) ((char *)(bp) - GET_SIZE(((char *)(bp) - DSIZE)))

/*
 * Given block ptr bp, compute the allocated bit of its next and previous blocks
 */
#define NEXT_ALLOC(bp) (GET_ALLOC(HDRP(NEXT_BLKP(bp))))
#define PREV_ALLOC(bp) (GET_ALLOC(FTRP(PREV_BLKP(bp))))

static char *heap_listp;

/* free list */
#define FREE_LIST_NUM 64
static char **free_lists;

/* Computes floor(log2(x)) */
static size_t lg2(uint64_t x) {
  size_t h0, h1, h2, h4, h8, h16;
  h16 = !!(x >> 16) << 4;
  x >>= h16;
  h8 = !!(x >> 8) << 3;
  x >>= h8;
  h4 = !!(x >> 4) << 2;
  x >>= h4;
  h2 = !!(x >> 2) << 1;
  x >>= h2;
  h1 = !!(x >> 1);
  x >>= h1;
  h0 = x;
  return h0 + h1 + h2 + h4 + h8 + h16;
}

/* Compute index of free list */
static size_t free_list_index(size_t size) {
  size_t index = lg2(size);

  /* 24~31 -> 0, 32~63 -> 1, ... */
  if (index <= 4)
    return 0;

  index -= 4;
  if (index >= FREE_LIST_NUM)
    index = FREE_LIST_NUM - 1;

  return index;
}

/* Insert bp at the front of the NULL-terminated explicit free list. */
static void insert_free_block(void *bp) {
  size_t index = free_list_index(GET_BLK_SIZE(bp));
  void *free_listp = free_lists[index];

  assert(!GET_BLK_ALLOC(bp));
  assert(GET_BLK_SIZE(bp) >= MIN_BLOCK_SIZE);

  PREV_FREEP(bp) = NULL;
  NEXT_FREEP(bp) = free_listp;

  if (free_listp != NULL)
    PREV_FREEP(free_listp) = bp;

  free_lists[index] = bp;
}

/* Remove bp from the explicit free list. */
static void remove_free_block(void *bp) {
  size_t index = free_list_index(GET_BLK_SIZE(bp));

  void *prev;
  void *next;

  assert(!GET_BLK_ALLOC(bp));
  assert(GET_BLK_SIZE(bp) >= MIN_BLOCK_SIZE);
  prev = PREV_FREEP(bp);
  next = NEXT_FREEP(bp);

  if (prev != NULL)
    NEXT_FREEP(prev) = next;
  else
    free_lists[index] = next;

  if (next != NULL)
    PREV_FREEP(next) = prev;
}

/*
 * coalesce - Merge bp with any adjacent free blocks.
 */
static void *coalesce(void *bp) {
  size_t prev_alloc = PREV_ALLOC(bp);
  size_t next_alloc = NEXT_ALLOC(bp);
  size_t size = GET_BLK_SIZE(bp);
  void *prev_bp = PREV_BLKP(bp);
  void *next_bp = NEXT_BLKP(bp);

  if (!prev_alloc) {
    remove_free_block(prev_bp);
    size += GET_BLK_SIZE(prev_bp);
    bp = prev_bp;
  }

  if (!next_alloc) {
    remove_free_block(next_bp);
    size += GET_BLK_SIZE(next_bp);
  }

  PUT(HDRP(bp), PACK(size, 0));
  PUT(FTRP(bp), PACK(size, 0));
  insert_free_block(bp);
  return bp;
}

/*
 * extend_heap - extend the heap by words
 */
static void *extend_heap(size_t words) {
  char *bp;
  size_t size;

  /* Allocate even number of words */
  size = (words % 2) ? (words + 1) * WSIZE : words * WSIZE;
  if ((long)(bp = mem_sbrk(size)) == -1)
    return NULL;

  /* Initialize free block header/footer and the epilogue header */
  PUT(HDRP(bp), PACK(size, 0));         /* header */
  PUT(FTRP(bp), PACK(size, 0));         /* footer */
  PUT(HDRP(NEXT_BLKP(bp)), PACK(0, 1)); /* new epilogue header */

  /* Coalesce if the previous block was free */
  return coalesce(bp);
}

/*
 * find_fit - find a block that fits the adjusted bloack size
 */
static void *find_fit(size_t asize) {
  for (size_t i = free_list_index(asize); i < FREE_LIST_NUM; i++) {
    void *best = NULL;
    size_t best_size = SIZE_MAX;

    for (void *bp = free_lists[i]; bp != NULL; bp = NEXT_FREEP(bp)) {
      size_t block_size = GET_BLK_SIZE(bp);

      if (block_size >= asize && block_size < best_size) {
        best = bp;
        best_size = block_size;

        if (block_size == asize)
          return bp;
      }
    }

    if (best != NULL)
      return best;
  }

  return NULL;
}

/*
 * place - place the req block to the start of the free block
 */
static void place(void *bp, size_t asize) {
  size_t size = GET_BLK_SIZE(bp);
  assert(size >= asize);

  remove_free_block(bp);

  if (size - asize >= MIN_BLOCK_SIZE) { /* Split off a usable free block. */
    PUT(HDRP(bp), PACK(asize, 1));
    PUT(FTRP(bp), PACK(asize, 1));

    /* Set the following header/footer of the new free block */
    PUT(HDRP(NEXT_BLKP(bp)), PACK(size - asize, 0)); /* new free block header */
    PUT(FTRP(NEXT_BLKP(bp)), PACK(size - asize, 0)); /* new free block footer */
    insert_free_block(NEXT_BLKP(bp));
  } else {
    /* Avoid leaving an unusable splinter between physical blocks. */
    PUT(HDRP(bp), PACK(size, 1));
    PUT(FTRP(bp), PACK(size, 1));
  }
}

/*
 * mm_init - initialize the malloc package.
 */
int mm_init(void) {
  if ((free_lists = mem_sbrk(FREE_LIST_NUM * DSIZE)) == (void *)-1) {
    return -1;
  }
  for (int i = 0; i < FREE_LIST_NUM; i++) {
    free_lists[i] = NULL;
  }

  if ((heap_listp = mem_sbrk(4 * WSIZE)) == (void *)-1)
    return -1;
  PUT(heap_listp, 0);                            /* Alignment padding */
  PUT(heap_listp + (1 * WSIZE), PACK(DSIZE, 1)); /* Prologue header */
  PUT(heap_listp + (2 * WSIZE), PACK(DSIZE, 1)); /* Prologue footer */
  PUT(heap_listp + (3 * WSIZE), PACK(0, 1));     /* Epilogue header */
  heap_listp += 2 * WSIZE;

  /* Extend the empty heap with a free block of CHUNKSIZE bytes */
  if (extend_heap(CHUNKSIZE / WSIZE) == NULL)
    return -1;
  return 0;
}

/*
 * mm_malloc - Allocate a block by incrementing the brk pointer.
 *     Always allocate a block whose size is a multiple of the alignment.
 */
void *mm_malloc(size_t size) {
  size_t asize;      /* Adjusted block size */
  size_t extendsize; /* Amount to extend heap if no fit */
  char *bp;

  /* Ignore spurious requests */
  if (size == 0)
    return NULL;

  /* Adjust block size to include overhead and alignment reqs */
  asize = ALIGN(size + DSIZE);
  asize = MAX(asize, MIN_BLOCK_SIZE);

  /* Search the free list for a fit */
  if ((bp = find_fit(asize)) != NULL) {
    place(bp, asize);
    return bp;
  }

  /* No fit found, get more memory */
  extendsize = MAX(asize, CHUNKSIZE);
  if ((bp = extend_heap(extendsize / WSIZE)) == NULL)
    return NULL;
  place(bp, asize);

  return bp;
}

/*
 * mm_free - Freeing a block does nothing.
 */
void mm_free(void *ptr) {
  SET_ALLOC(HDRP(ptr), 0);
  SET_ALLOC(FTRP(ptr), 0);
  coalesce(ptr);
}

/*
 * mm_realloc - Resize a block by allocating a new block, copying the old
 * payload, and freeing the old block.
 */
void *mm_realloc(void *ptr, size_t size) {
  size_t asize = MAX(ALIGN(size + DSIZE), MIN_BLOCK_SIZE);
  size_t oldsize = GET_BLK_SIZE(ptr);

  void *next_bp = NEXT_BLKP(ptr);
  if (asize <= oldsize) {
    return ptr;
  }

  if (!GET_BLK_ALLOC(next_bp) && oldsize + GET_BLK_SIZE(next_bp) >= asize) {
    size_t total = oldsize + GET_BLK_SIZE(next_bp);

    remove_free_block(next_bp);

    PUT(HDRP(ptr), PACK(total, 1));
    PUT(FTRP(ptr), PACK(total, 1));

    return ptr;
  }

  void *newptr;
  size_t copy_size;

  if (ptr == NULL)
    return mm_malloc(size);

  if (size == 0) {
    mm_free(ptr);
    return NULL;
  }

  newptr = mm_malloc(size);
  if (newptr == NULL)
    return NULL;

  copy_size = MIN(size, GET_BLK_SIZE(ptr) - DSIZE);
  memcpy(newptr, ptr, copy_size);
  mm_free(ptr);
  return newptr;
}
