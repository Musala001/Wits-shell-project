# Makefile for witsshell

CC = gcc
CFLAGS = -Wall -Wextra -std=c11
TARGET = witsshell
SRC = witsshell.c

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC)

clean:
	rm -f $(TARGET) *.o
