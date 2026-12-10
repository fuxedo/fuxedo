JAVA ?= java
JAVAC ?= javac
JAR ?= jar
BUILD ?= build
SOURCES := $(wildcard src/main/java/bea/jolt/*.java)
CLASSES := $(BUILD)/classes
ARTIFACT := $(BUILD)/jolt.jar
TEST_SOURCES := $(wildcard src/test/java/bea/jolt/*.java src/test/java/examples/*.java)
TEST_CLASSES := $(BUILD)/test-classes

.PHONY: all clean test integration

all: $(ARTIFACT)

$(ARTIFACT): $(SOURCES)
	rm -rf $(CLASSES)
	mkdir -p $(CLASSES)
	$(JAVAC) --release 8 -Xlint:all,-options -d $(CLASSES) $(SOURCES)
	$(JAR) --create --file $@ -C $(CLASSES) .

$(TEST_CLASSES): $(ARTIFACT) $(TEST_SOURCES)
	rm -rf $@
	mkdir -p $@
	$(JAVAC) --release 8 -Xlint:all,-options -cp $(ARTIFACT) -d $@ $(TEST_SOURCES)

test: $(TEST_CLASSES)
	$(JAVA) -ea -cp $(ARTIFACT):$(TEST_CLASSES) bea.jolt.FakeTransportTest

integration: test
	python3 tests/integration.py

clean:
	rm -rf $(BUILD)
