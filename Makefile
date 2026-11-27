CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -pthread -Iinclude
TARGET = mini_redis
CORE = src/KeyValueStore.cpp
SOURCES = src/main.cpp $(CORE)
HEADERS = include/KeyValueStore.h
TEST_TARGET = test_mini_redis
TEST_SOURCES = tests/test_mini_redis.cpp

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $(TARGET)

$(TEST_TARGET): $(CORE) $(TEST_SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(CORE) $(TEST_SOURCES) -o $(TEST_TARGET)

test: $(TEST_TARGET)
	./$(TEST_TARGET)

clean:
	rm -f $(TARGET) $(TEST_TARGET)

.PHONY: all test clean
