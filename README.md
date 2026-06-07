# 🕹️ TetrisMem: Compacting Garbage Collector Engine

A custom, low-level virtual memory allocator and sliding compacting garbage collection engine written in pure C. This project demonstrates core memory systems engineering primitives, transitioning from raw operating system calls to an indirection-tracked, defragmenting heap architecture.

### Why "TetrisMem"?

Standard memory allocators leave empty, fragmented gaps scattered across the heap when data is deleted. Eventually, the allocator fails to find a large enough continuous space for new objects, even if plenty of total free bytes exist.

**TetrisMem** solves this using a custom **Sliding Compaction Engine**. Just like clearing rows and packing blocks tightly at the bottom of a Tetris board, this engine traces active memory, reclaims dead space, and slides all surviving objects down into a single, continuous block of physical memory—leaving a massive open runway of free space at the top of the arena.

---

## Current Architecture & Completed Features

The core engine provides a fully operational, single-threaded **Compacting Allocator & Mark-Sweep-Compact GC** pipeline.

* **Virtual Memory Provisioning:** Circumvents standard heap allocation layers by requesting massive, continuous virtual memory regions directly from the operating system kernel via `mmap` anonymous private maps.
* **Strict 16-Byte Memory Alignment:** Built-in bitwise alignment masks guarantee that every header and object payload is exactly 16-byte aligned, maintaining hardware compliance and cache-line friendliness.
* **The Indirection Table (`HandleRegistry`):** To prevent dangling pointers during memory movement, application-level smart pointers (`gc_ptr`) track a stable index in a central registry instead of pointing directly to volatile physical memory addresses.
* **Best-Fit Allocator Engine:** Scans the managed arena using a best-fit strategy to minimize immediate fragmentation, splitting large free blocks into smaller chunks if they exceed the requested object size plus metadata overhead thresholds.
* **Type-Described Allocations:** Every memory object is tagged with a structural `TypeDescriptor` identifying properties like the underlying type name and payload size.
* **Complete 4-Step Lifecycle Pipeline:**
1. **Mark Phase:** Treats the handle registry as the application's root set, traversing active handles and flipping metadata bits on live physical blocks.
2. **Sweep Phase:** Performs a sequential linear boundary scan across the heap, immediately marking dead blocks as unallocated.
3. **Handle Updating:** Runs a deterministic pass that looks at surviving nodes, pre-calculates their future packed positions, and remaps the indirection registry handles before objects physically shift.
4. **Sliding Compaction:** Uses safe memory transfers (`memmove`) to slide all surviving data chunks down to the absolute bottom of the heap, consolidating all free space at the top.



---

## Layout Model

```text
Application Level:        [ gc_ptr (Handle Index) ]
                                    │
                                    ▼
Indirection Registry:     [ HandleRegistry Table ] ───► Maps Handle Index to Physical Memory
                                                                    │
                                                                    ▼
Physical Virtual Heap:    [ Block Header ][ 16-Byte Payload Data ] (Continuously Compacted)

```

---

## Quick Start & Verification

### Compilation

Compile the standalone source package directly with any standard C compiler (such as GCC or Clang):

```bash
gcc -O2 main.c -o tetrismem_engine

```

### Execution Output Check

Running the binary verifies the system state under manual mutator stress, revealing the allocation layout, the execution of the tracing phase, and the deterministic remapping step:

```bash
./tetrismem_engine

```

---

## Future Development Roadmap

The baseline operational engine will scale into a production-tier memory layout manager through the following three distinct optimization phases:

### Phase 1: Multi-Threaded Synchronization & Safepoints

* **Thread Safety Lockout:** Inject mutex synchronization barriers around the `gc_malloc` allocation path and the `HandleRegistry` transactional boundaries to prevent resource racing.
* **Stop-The-World (STW) Control:** Build a global coordination barrier mechanism. When a collection cycle is forced or triggered, it pauses all mutator execution context states safely, guaranteeing a static memory landscape while the GC sweeps and moves physical structures.

### Phase 2: Size-Segregated Optimization Bins

* **Segregated Free Lists:** Replace the standard single-arena best-fit pointer search loop with dedicated size-segregated allocation bins.
* **Constant-Time Allocation ($O(1)$):** Route requests into discrete, pre-sized index pools (e.g., separate channels holding constant 16-byte metadata nodes, 32-byte fields, or giant custom buffers) to achieve near constant-time complexity execution speeds.

### Phase 3: Global Ecosystem Hooking & Benchmarking

* **C++ Operator Overloading:** Transition compilation targets to C++ frameworks to intercept global instantiation controls. By completely overloading the global `operator new` and `operator delete` keywords, regular object construction seamlessly defaults to our custom GC architecture.
* **Latency & Throughput Profiling:** Hook up standard benchmarking suites to measure operational metrics, tracking precise hardware memory footprint bloat, total latency times of STW pauses, and maximum allocation throughput bounds under intense multithreaded simulation.
