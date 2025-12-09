# Line
This is a command line utility to output the n-th line of a file.

It optimizes the search using SIMD operations (Single instruction, multiple data).

Works for both DOS and Unix files.

### Compile
To compile you'll need to run:
```shell
clang -O3 -Wall -Wextra -march=native -o line line.c
```
