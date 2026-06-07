#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <sys/mman.h>
#include <string.h>

#define ALIGNMENT 16
#define ALIGN_MASK (~(ALIGNMENT - 1))
#define ALLOC_FLAG 1
#define MARK_FLAG 2
#define MAX_HANDLES 1024

typedef struct TypeDescriptor {
    const char* type_name;
    size_t size;
} TypeDescriptor;

typedef struct BlockHeader {
    size_t size_and_flags;
    const TypeDescriptor* type_desc;
} BlockHeader;

typedef struct Heap {
    void* base_address;
    size_t capacity;
    void* high_water_mark;
} Heap;

typedef struct HandleRegistry {
    void* physical_addresses[MAX_HANDLES];
    size_t ref_counts[MAX_HANDLES];
    size_t count;
} HandleRegistry;

typedef struct gc_ptr {
    size_t handle;
} gc_ptr;

HandleRegistry global_registry;
Heap global_heap;

bool heap_init(Heap* heap, size_t initial_size) {
    heap->capacity = initial_size;
    heap->base_address = mmap(NULL, heap->capacity, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    if (heap->base_address == MAP_FAILED) {
        heap->base_address = NULL;
        heap->high_water_mark = NULL;
        return false;
    }
    heap->high_water_mark = heap->base_address;
    return true;
}

void heap_destroy(Heap* heap) {
    if (heap->base_address) {
        munmap(heap->base_address, heap->capacity);
        heap->base_address = NULL;
        heap->high_water_mark = NULL;
    }
}

size_t align_size(size_t size) {
    return (size + ALIGNMENT - 1) & ALIGN_MASK;
}

uintptr_t align_address(uintptr_t address) {
    return (address + ALIGNMENT - 1) & ALIGN_MASK;
}

void set_marked(BlockHeader* header, bool marked) {
    if (marked) {
        header->size_and_flags |= MARK_FLAG;
    } else {
        header->size_and_flags &= ~MARK_FLAG;
    }
}

bool is_marked(const BlockHeader* header) {
    return (header->size_and_flags & MARK_FLAG) != 0;
}

void set_allocated(BlockHeader* header, bool allocated) {
    if (allocated) {
        header->size_and_flags |= ALLOC_FLAG;
    } else {
        header->size_and_flags &= ~ALLOC_FLAG;
    }
}

bool is_allocated(const BlockHeader* header) {
    return (header->size_and_flags & ALLOC_FLAG) != 0;
}

size_t get_size(const BlockHeader* header) {
    return header->size_and_flags & ALIGN_MASK;
}

void* heap_allocate(Heap* heap, size_t size) {
    size_t requested_size = align_size(size);
    size_t header_size = align_size(sizeof(BlockHeader));
    
    BlockHeader* best_block = NULL;
    size_t best_size = (size_t)-1;
    
    uintptr_t curr = (uintptr_t)heap->base_address;
    while (curr < (uintptr_t)heap->high_water_mark) {
        BlockHeader* header = (BlockHeader*)curr;
        size_t b_size = get_size(header);
        
        if (!is_allocated(header) && b_size >= requested_size) {
            if (b_size < best_size) {
                best_size = b_size;
                best_block = header;
            }
        }
        curr += header_size + b_size;
    }
    
    if (best_block != NULL) {
        if (best_size >= requested_size + header_size + ALIGNMENT) {
            BlockHeader* next_header = (BlockHeader*)((uintptr_t)best_block + header_size + requested_size);
            next_header->size_and_flags = (best_size - requested_size - header_size) & ALIGN_MASK;
            next_header->type_desc = NULL;
            best_block->size_and_flags = requested_size | ALLOC_FLAG;
        } else {
            best_block->size_and_flags |= ALLOC_FLAG;
        }
        return (void*)((uintptr_t)best_block + header_size);
    }
    
    uintptr_t current_address = (uintptr_t)heap->high_water_mark;
    uintptr_t aligned_address = align_address(current_address);
    size_t total_needed = header_size + requested_size;
    uintptr_t limit = (uintptr_t)heap->base_address + heap->capacity;
    
    if (aligned_address + total_needed > limit) {
        return NULL;
    }
    
    BlockHeader* header = (BlockHeader*)aligned_address;
    header->size_and_flags = requested_size | ALLOC_FLAG;
    header->type_desc = NULL;
    heap->high_water_mark = (void*)(aligned_address + total_needed);
    
    return (void*)(aligned_address + header_size);
}

void registry_init(HandleRegistry* registry) {
    registry->count = 0;
    for (size_t i = 0; i < MAX_HANDLES; i++) {
        registry->physical_addresses[i] = NULL;
        registry->ref_counts[i] = 0;
    }
}

size_t registry_allocate_handle(HandleRegistry* registry, void* physical_ptr) {
    for (size_t i = 0; i < MAX_HANDLES; i++) {
        if (registry->ref_counts[i] == 0) {
            registry->physical_addresses[i] = physical_ptr;
            registry->ref_counts[i] = 1;
            registry->count++;
            return i;
        }
    }
    return (size_t)-1;
}

void registry_add_ref(HandleRegistry* registry, size_t handle_idx) {
    if (handle_idx < MAX_HANDLES && registry->ref_counts[handle_idx] > 0) {
        registry->ref_counts[handle_idx]++;
    }
}

void registry_release_handle(HandleRegistry* registry, size_t handle_idx) {
    if (handle_idx < MAX_HANDLES && registry->ref_counts[handle_idx] > 0) {
        registry->ref_counts[handle_idx]--;
        if (registry->ref_counts[handle_idx] == 0) {
            registry->physical_addresses[handle_idx] = NULL;
            registry->count--;
        }
    }
}

gc_ptr gc_ptr_init(void* ptr) {
    gc_ptr p;
    if (ptr) {
        p.handle = registry_allocate_handle(&global_registry, ptr);
    } else {
        p.handle = (size_t)-1;
    }
    return p;
}

gc_ptr gc_ptr_copy(const gc_ptr* src) {
    gc_ptr p;
    p.handle = src->handle;
    if (p.handle != (size_t)-1) {
        registry_add_ref(&global_registry, p.handle);
    }
    return p;
}

gc_ptr gc_ptr_move(gc_ptr* src) {
    gc_ptr p;
    p.handle = src->handle;
    src->handle = (size_t)-1;
    return p;
}

void gc_ptr_destroy(gc_ptr* p) {
    if (p->handle != (size_t)-1) {
        registry_release_handle(&global_registry, p->handle);
        p->handle = (size_t)-1;
    }
}

void* gc_ptr_get(gc_ptr p) {
    if (p.handle == (size_t)-1) return NULL;
    return global_registry.physical_addresses[p.handle];
}

BlockHeader* gc_ptr_get_header(gc_ptr p) {
    void* physical_ptr = gc_ptr_get(p);
    if (!physical_ptr) return NULL;
    
    size_t header_size = align_size(sizeof(BlockHeader));
    return (BlockHeader*)((uintptr_t)physical_ptr - header_size);
}

gc_ptr gc_alloc_object(Heap* heap, const TypeDescriptor* desc) {
    if (!desc) {
        gc_ptr null_ptr = { (size_t)-1 };
        return null_ptr;
    }

    void* raw_ptr = heap_allocate(heap, desc->size);
    if (!raw_ptr) {
        gc_ptr null_ptr = { (size_t)-1 };
        return null_ptr;
    }

    size_t header_size = align_size(sizeof(BlockHeader));
    BlockHeader* header = (BlockHeader*)((uintptr_t)raw_ptr - header_size);

    header->type_desc = desc;
    header->size_and_flags |= ALLOC_FLAG;

    return gc_ptr_init(raw_ptr);
}

void gc_mark_phase(HandleRegistry* registry) {
    printf("\n--- GC Phase 1: Mark Phase (Day 8) ---\n");
    size_t header_size = align_size(sizeof(BlockHeader));

    for (size_t i = 0; i < MAX_HANDLES; i++) {
        if (registry->ref_counts[i] > 0 && registry->physical_addresses[i] != NULL) {
            void* physical_ptr = registry->physical_addresses[i];
            BlockHeader* header = (BlockHeader*)((uintptr_t)physical_ptr - header_size);
            
            if (is_allocated(header) && !is_marked(header)) {
                set_marked(header, true);
                printf("  [Marked] Active Root Handle [%zu] -> Type: %s at %p\n", 
                       i, header->type_desc ? header->type_desc->type_name : "Raw Data", (void*)header);
            }
        }
    }
}

void gc_sweep_phase(Heap* heap) {
    printf("\n--- GC Phase 2: Sweep Phase (Day 9) ---\n");
    
    uintptr_t curr = (uintptr_t)heap->base_address;
    uintptr_t high_water = (uintptr_t)heap->high_water_mark;
    size_t header_size = align_size(sizeof(BlockHeader));
    
    size_t reclaimed_count = 0;
    size_t survivor_count = 0;

    while (curr < high_water) {
        BlockHeader* header = (BlockHeader*)curr;
        size_t block_size = get_size(header);
        
        if (is_allocated(header)) {
            if (is_marked(header)) {
                set_marked(header, false);
                survivor_count++;
                printf("  [Keep] Survivor at %p, Type: %s (Unmarked for next cycle)\n", 
                       (void*)header, header->type_desc ? header->type_desc->type_name : "Raw Data");
            } else {
                set_allocated(header, false);
                reclaimed_count++;
                printf("  [Reclaim] Freeing garbage memory block at %p, Type: %s (Size: %zu bytes)\n", 
                       (void*)header, header->type_desc ? header->type_desc->type_name : "Raw Data", block_size);
                
                header->type_desc = NULL; 
            }
        } else {
            printf("  [Skip] Existing free chunk encountered at %p (Size: %zu bytes)\n", (void*)header, block_size);
        }
        
        curr += header_size + block_size;
    }
    
    printf("Sweep Phase Complete. Reclaimed: %zu blocks | Kept: %zu blocks\n\n", reclaimed_count, survivor_count);
}

void gc_update_handles(Heap* heap, HandleRegistry* registry) {
    printf("\n--- GC Phase 3: Handle Updating Pass (Day 11) ---\n");
    uintptr_t curr = (uintptr_t)heap->base_address;
    uintptr_t high_water = (uintptr_t)heap->high_water_mark;
    size_t header_size = align_size(sizeof(BlockHeader));
    uintptr_t dest = (uintptr_t)heap->base_address;
    while (curr < high_water) {
        BlockHeader* header = (BlockHeader*)curr;
        size_t block_size = get_size(header);
        if (is_allocated(header)) {
            void* old_physical_ptr = (void*)(curr + header_size);
            void* new_physical_ptr = (void*)(dest + header_size);
            for (size_t i = 0; i < MAX_HANDLES; i++) {
                if (registry->ref_counts[i] > 0 && registry->physical_addresses[i] == old_physical_ptr) {
                    registry->physical_addresses[i] = new_physical_ptr;
                    printf("  [Remap Handle] Handle [%zu] updated: %p -> %p\n", i, old_physical_ptr, new_physical_ptr);
                }
            }
            dest += header_size + block_size;
        }
        curr += header_size + block_size;
    }
}

void gc_compact_heap(Heap* heap) {
    printf("\n--- GC Phase 4: Compaction Engine (Day 10) ---\n");
    uintptr_t curr = (uintptr_t)heap->base_address;
    uintptr_t high_water = (uintptr_t)heap->high_water_mark;
    size_t header_size = align_size(sizeof(BlockHeader));
    uintptr_t dest = (uintptr_t)heap->base_address;
    size_t relocated_count = 0;
    while (curr < high_water) {
        BlockHeader* header = (BlockHeader*)curr;
        size_t block_size = get_size(header);
        size_t total_block_size = header_size + block_size;
        if (is_allocated(header)) {
            if (dest != curr) {
                printf("  [Relocate] Moving block from %p to %p (Type: %s, Size: %zu bytes)\n",
                       (void*)curr, (void*)dest, 
                       header->type_desc ? header->type_desc->type_name : "Raw Data", 
                       block_size);
                memmove((void*)dest, (void*)curr, total_block_size);
                relocated_count++;
            } else {
                printf("  [No-Op] Block at %p is already optimally packed\n", (void*)curr);
            }
            dest += total_block_size;
        }
        curr += total_block_size;
    }
    heap->high_water_mark = (void*)dest;
    printf("Compaction Complete. Relocated %zu blocks. New High Water Mark: %p\n\n", relocated_count, heap->high_water_mark);
}

void gc_collect() {
    gc_mark_phase(&global_registry);
    gc_sweep_phase(&global_heap);
    gc_update_handles(&global_heap, &global_registry);
    gc_compact_heap(&global_heap);
}

int main() {
    const size_t HEAP_SIZE = 64 * 1024 * 1024;

    if (!heap_init(&global_heap, HEAP_SIZE)) {
        return 1;
    }
    registry_init(&global_registry);

    TypeDescriptor IntArrayType = { .type_name = "int_array_32", .size = 32 };
    TypeDescriptor CustomStructType = { .type_name = "user_node_struct", .size = 64 };
    TypeDescriptor StringType = { .type_name = "string_buffer", .size = 16 };

    gc_ptr ptr1 = gc_alloc_object(&global_heap, &IntArrayType);
    gc_ptr ptr2 = gc_alloc_object(&global_heap, &CustomStructType);
    gc_ptr ptr3 = gc_alloc_object(&global_heap, &StringType);

    printf("[Mutator] Dropping reference to ptr2 (User Node Struct)...\n");
    gc_ptr_destroy(&ptr2); 

    gc_collect();

    printf("[Mutator] Allocating a new small object to verify reclaimed hole can be reused...\n");
    TypeDescriptor SmallFloatType = { .type_name = "float_vector", .size = 16 };
    gc_ptr ptr4 = gc_alloc_object(&global_heap, &SmallFloatType);
    
    BlockHeader* h4 = gc_ptr_get_header(ptr4);
    if (h4) {
        printf("New object successfully placed at: %p (Type: %s)\n", (void*)h4, h4->type_desc->type_name);
    }

    gc_ptr_destroy(&ptr1);
    gc_ptr_destroy(&ptr3);
    gc_ptr_destroy(&ptr4);
    heap_destroy(&global_heap);
    
    return 0;
}
