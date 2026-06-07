# Compacting Garbage Collector Engine (C Implementation)

A custom, low-level memory allocation and compacting garbage collection engine written in pure C. This project demonstrates core memory systems engineering primitives, transitioning from raw system calls to an indirection-tracked, defragmenting heap allocator.

---

## Current Implementation Status (Days 1–11 Complete)

The engine provides a fully operational, single-threaded **Compacting Allocator & Mark-Sweep-Compact GC** pipeline.

### Core Architecture Features

* **Virtual Memory Provisioning:** Circumvents standard heap allocation layers by requesting massive, continuous virtual memory regions directly from the operating system kernel via `mmap` anonymous private maps.
* **Strict 16-Byte Memory Alignment:** Built-in bitwise alignment masks guarantee that every header and object payload is exactly 16-byte aligned, maintaining hardware compliance and cache-line friendliness.
* **Indirection Registry (`HandleRegistry`):** To prevent dangling pointers during memory movement, the engine implements a central handle indirection table. Application pointers (`gc_ptr`) track an integer handle index instead of physical memory addresses.
* **Best-Fit Allocator Engine:** Scans the managed arena using a best-fit strategy to minimize immediate fragmentation, splitting large free blocks into smaller chunks if they exceed the requested object size plus metadata overhead thresholds.
* **Type-Described Allocations:** Every memory object is tagged with a `TypeDescriptor` identifying structural properties like the underlying type name and payload size.
* **Full 4-Step Mark-Sweep-Compact Cycle:**
1. **Mark Phase:** Treats the handle registry as the application's root set, traversing active handles and flagging live physical blocks.
2. **Sweep Phase:** Performs a sequential linear boundary scan across the heap, immediately marking dead blocks as unallocated.
3. **Handle Updating:** Executes a deterministic pass that looks at surviving nodes, calculates their future packed positions, and remaps the indirection registry before objects physically shift.
4. **Two-Finger Sliding Compaction:** Uses safe memory transfers (`memmove`) to slide all surviving data chunks down to the absolute bottom of the heap. This eliminates external fragmentation, resets the high-water mark, and exposes a singular, continuous block of free memory at the top.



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
gcc -O2 main.c -o gc_engine

```

### Execution Output Check

Running the binary verifies the system state under manual mutator stress, revealing the allocation layout, the execution of the tracing phase, and the deterministic remapping step:

```bash
./gc_engine

```

---

## Future Development Roadmap (Days 12–14)

The baseline operational engine will scale into a production-tier memory layout manager through the following three distinct optimization phases:

### Phase 1: Multi-Threaded Synchronization & Safepoints (Day 12)

* **Thread Safety Lockout:** Inject mutex synchronization barriers around the `gc_malloc` allocation path and the `HandleRegistry` transactional boundaries to prevent resource racing.
* **Stop-The-World (STW) Control:** Build a global coordination barrier mechanism. When a collection cycle is forced or triggered, it pauses all mutator execution context states safely, guaranteeing a static memory landscape while the GC sweeps and moves physical structures.

### Phase 2: Size-Segregated Optimization Bins (Day 13)

* **Segregated Free Lists:** Replace the standard single-arena best-fit pointer search loop with dedicated size-segregated allocation bins.
* **Constant-Time Allocation ($O(1)$):** Route requests into discrete, pre-sized index pools (e.g., separate channels holding constant 16-byte metadata nodes, 32-byte fields, or giant custom buffers) to achieve near constant-time complexity execution speeds.

### Phase 3: Global Ecosystem Hooking & Benchmarking (Day 14)

* **C++ Operator Overloading:** Transition compilation targets to C++ frameworks to intercept global instantiation controls. By completely overloading the global `operator new` and `operator delete` keywords, regular object construction seamlessly defaults to our custom GC architecture.
* **Latency & Throughput Profiling:** Hook up standard benchmarking suites to measure operational metrics, tracking precise hardware memory footprint bloat, total latency times of STW pauses, and maximum allocation throughput bounds under intense multithreaded simulation.
