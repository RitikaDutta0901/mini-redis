#include "KeyValueStore.h"

#include <cstdio>
#include <iostream>
#include <list>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace std;

namespace {

struct ReferenceStore {
    explicit ReferenceStore(size_t max_capacity) : capacity(max_capacity) {
        if (capacity == 0) {
            capacity = 1;
        }
    }

    void set(const string &key, const string &value) {
        auto it = values.find(key);
        if (it != values.end()) {
            it->second = value;
            lru.splice(lru.begin(), lru, positions[key]);
        } else {
            if (values.size() >= capacity) {
                string old_key = lru.back();
                lru.pop_back();
                values.erase(old_key);
                positions.erase(old_key);
            }
            lru.push_front(key);
            values[key] = value;
            positions[key] = lru.begin();
        }
    }

    bool get(const string &key, string &value) {
        auto it = values.find(key);
        if (it == values.end()) {
            return false;
        }
        value = it->second;
        lru.splice(lru.begin(), lru, positions[key]);
        return true;
    }

    bool remove(const string &key) {
        auto it = values.find(key);
        if (it == values.end()) {
            return false;
        }
        lru.erase(positions[key]);
        positions.erase(key);
        values.erase(it);
        return true;
    }

    size_t capacity;
    list<string> lru;
    unordered_map<string, string> values;
    unordered_map<string, list<string>::iterator> positions;
};

struct TestRunner {
    void check(bool condition, const string &message) {
        lock_guard<mutex> guard(lock);
        ++total;
        if (condition) {
            return;
        }
        ++failed;
        if (failed <= 20) {
            cerr << "FAIL: " << message << '\n';
        }
    }

    void finish() {
        cout << "\nRan " << total << " test cases: " << (total - failed)
             << " passed, " << failed << " failed\n";
    }

    mutex lock;
    int total = 0;
    int failed = 0;
};

string make_key(int index) {
    return "key_" + to_string(index);
}

string make_value(int index) {
    return "value_" + to_string(index);
}

void test_basic_operations(TestRunner &runner) {
    const string wal = "test_basic_mini_redis.wal";
    remove(wal.c_str());
    {
        KeyValueStore store(100, wal);
        string value;

        runner.check(!store.get("missing", value), "GET on empty store returns false");

        store.set("alpha", "1");
        runner.check(store.get("alpha", value) && value == "1", "SET then GET returns stored value");

        store.set("alpha", "2");
        runner.check(store.get("alpha", value) && value == "2", "SET overwrites existing value");

        runner.check(store.remove("alpha"), "DEL existing key returns true");
        runner.check(!store.remove("alpha"), "DEL missing key returns false");
        runner.check(!store.get("alpha", value), "GET after DEL returns false");
    }
    remove(wal.c_str());
}

void test_lru_eviction(TestRunner &runner) {
    const string wal = "test_lru_mini_redis.wal";
    remove(wal.c_str());
    {
        KeyValueStore store(3, wal);
        string value;

        store.set("a", "1");
        store.set("b", "2");
        store.set("c", "3");

        runner.check(store.get("a", value) && value == "1", "LRU: access a before eviction");

        store.set("d", "4");

        runner.check(store.get("a", value), "LRU: recently used a survives eviction");
        runner.check(!store.get("b", value), "LRU: least recently used b is evicted");
        runner.check(store.get("c", value), "LRU: untouched c survives");
        runner.check(store.get("d", value), "LRU: newly inserted d is present");
    }
    remove(wal.c_str());
}

void test_capacity_guard(TestRunner &runner) {
    const string wal = "test_capacity_mini_redis.wal";
    remove(wal.c_str());
    {
        KeyValueStore store(0, wal);
        string value;

        store.set("only", "one");
        runner.check(store.get("only", value) && value == "one",
                     "capacity 0 is normalized to 1");

        store.set("second", "two");
        runner.check(!store.get("only", value), "capacity 1 evicts previous key");
        runner.check(store.get("second", value) && value == "two",
                     "capacity 1 keeps the newest key");
    }
    remove(wal.c_str());
}

void test_persistence_replay(TestRunner &runner) {
    const string wal = "test_persistence_mini_redis.wal";
    remove(wal.c_str());

    ReferenceStore reference(4);
    {
        KeyValueStore store(4, wal);
        store.set("a", "1");
        store.set("b", "2");
        store.set("c", "3");
        store.set("d", "4");
        store.set("e", "5");

        reference.set("a", "1");
        reference.set("b", "2");
        reference.set("c", "3");
        reference.set("d", "4");
        reference.set("e", "5");

        store.remove("c");
        reference.remove("c");
    }

    {
        KeyValueStore reopened(4, wal);
        for (const auto &entry : reference.values) {
            string value;
            runner.check(reopened.get(entry.first, value) && value == entry.second,
                         "WAL replay restores key " + entry.first);
        }

        string value;
        runner.check(!reopened.get("c", value), "WAL replay preserves DEL");
        runner.check(!reopened.get("a", value), "WAL replay preserves eviction");
    }

    remove(wal.c_str());
}

void test_randomized_model(TestRunner &runner) {
    const string wal = "test_random_mini_redis.wal";
    remove(wal.c_str());

    constexpr int kRandomCases = 16000;
    constexpr int kKeyPool = 80;
    constexpr size_t kCapacity = 50;

    ReferenceStore reference(kCapacity);
    KeyValueStore store(kCapacity, wal);

    mt19937 rng(123456789u);
    uniform_int_distribution<int> op_dist(0, 9);
    uniform_int_distribution<int> key_dist(0, kKeyPool - 1);
    int value_counter = 0;

    for (int i = 0; i < kRandomCases; ++i) {
        int op = op_dist(rng);
        int key_index = key_dist(rng);
        string key = make_key(key_index);

        if (op < 5) {
            string value = make_value(value_counter++);
            store.set(key, value);
            reference.set(key, value);
            runner.check(true, "random SET");
        } else if (op < 8) {
            string actual;
            string expected;
            bool actual_found = store.get(key, actual);
            bool expected_found = reference.get(key, expected);
            runner.check(actual_found == expected_found &&
                             (!actual_found || actual == expected),
                         "random GET mismatch at case " + to_string(i));
        } else {
            bool actual = store.remove(key);
            bool expected = reference.remove(key);
            runner.check(actual == expected,
                         "random DEL result mismatch at case " + to_string(i));
        }
    }

    remove(wal.c_str());
}

void test_concurrent_eight_threads(TestRunner &runner) {
    const string wal = "test_threads_mini_redis.wal";
    remove(wal.c_str());

    constexpr int kThreads = 8;
    constexpr int kKeysPerThread = 250;
    constexpr size_t kCapacity = kThreads * kKeysPerThread * 2;

    KeyValueStore store(kCapacity, wal);
    vector<thread> workers;
    workers.reserve(kThreads);

    for (int thread_id = 0; thread_id < kThreads; ++thread_id) {
        workers.emplace_back([&store, &runner, thread_id]() {
            const string prefix = "thread" + to_string(thread_id) + "_";
            const string value_prefix = "value" + to_string(thread_id) + "_";

            for (int i = 0; i < kKeysPerThread; ++i) {
                store.set(prefix + to_string(i), value_prefix + to_string(i));
            }

            for (int i = 0; i < kKeysPerThread; ++i) {
                string value;
                bool found = store.get(prefix + to_string(i), value);
                runner.check(found && value == value_prefix + to_string(i),
                             "8-thread GET mismatch on thread " +
                                 to_string(thread_id) + " key " + to_string(i));
            }

            for (int i = 0; i < kKeysPerThread; i += 2) {
                runner.check(store.remove(prefix + to_string(i)),
                             "8-thread DEL failed on thread " +
                                 to_string(thread_id) + " key " + to_string(i));
            }
        });
    }

    for (auto &worker : workers) {
        worker.join();
    }

    for (int thread_id = 0; thread_id < kThreads; ++thread_id) {
        const string prefix = "thread" + to_string(thread_id) + "_";
        const string value_prefix = "value" + to_string(thread_id) + "_";

        for (int i = 0; i < kKeysPerThread; ++i) {
            string value;
            bool found = store.get(prefix + to_string(i), value);
            if (i % 2 == 0) {
                runner.check(!found, "8-thread final state: deleted key still present");
            } else {
                runner.check(found && value == value_prefix + to_string(i),
                             "8-thread final state: surviving key missing or corrupt");
            }
        }
    }

    remove(wal.c_str());
}

}  // namespace

int main() {
    TestRunner runner;

    test_basic_operations(runner);
    test_lru_eviction(runner);
    test_capacity_guard(runner);
    test_persistence_replay(runner);
    test_randomized_model(runner);
    test_concurrent_eight_threads(runner);

    runner.finish();
    return runner.failed == 0 ? 0 : 1;
}
