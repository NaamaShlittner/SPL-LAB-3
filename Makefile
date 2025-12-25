CC=gcc
CFLAGS=-g -Wall -std=c11
EXEC=myshell myPipeLine

all: clean $(EXEC)

myshell: myshell.o LineParser.o
	$(CC) $(CFLAGS) -o myshell myshell.o LineParser.o

myshell.o: myshell.c LineParser.h
	$(CC) $(CFLAGS) -c myshell.c

myPipeLine: myPipeLine.o
	$(CC) $(CFLAGS) -o myPipeLine myPipeLine.o

myPipeLine.o: myPipeLine.c
	$(CC) $(CFLAGS) -c myPipeLine.c

clean:
	rm -f *.o $(EXEC)
