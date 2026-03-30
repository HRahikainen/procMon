# procMon
/proc filesystem monitor

## Build
```bash
gcc main.c -o procmon -O2 -std=c99 -Wall -Werror -Wextra -Wpedantic -Wformat=2
```

## Run
```bash
# with defaults
./procmon
# with custom config
./procmon --mem_min 244 --cpu_max 88
```
