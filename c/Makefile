CC       := gcc
CFLAGS   := -std=gnu11 -Wall -Wextra -Werror -g -D_GNU_SOURCE -pthread
LDLIBS   := -pthread
BIN_DIR  := bin

CORE_SOURCES := 02_thread_basic.c \
                03_bounded_buffer.c \
                04_hello_threads.c \
                05_socket_basic.c \
                06_chat_server.c \
                06_chat_client.c \
                07_http_server.c
CORE_TARGETS := $(patsubst %.c,$(BIN_DIR)/%,$(CORE_SOURCES))

GTK_SOURCES := 08_gtk_basic.c 09_gtk_editor.c
GTK_TARGETS := $(patsubst %.c,$(BIN_DIR)/%,$(GTK_SOURCES))
GTK_CFLAGS  := $(shell pkg-config --cflags gtk+-3.0 2>/dev/null)
GTK_LIBS    := $(shell pkg-config --libs gtk+-3.0 2>/dev/null)

CGI_TARGET := www/cgi-bin/echo.cgi

.PHONY: all core gtk cgi clean list test screenshots

all: core cgi $(if $(strip $(GTK_LIBS)),gtk)

core: $(CORE_TARGETS)

gtk: $(GTK_TARGETS)

cgi: $(CGI_TARGET)

$(BIN_DIR)/%: %.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $< -o $@ $(LDLIBS)

$(BIN_DIR)/08_gtk_basic: 08_gtk_basic.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $(GTK_CFLAGS) $< -o $@ $(GTK_LIBS) $(LDLIBS)

$(BIN_DIR)/09_gtk_editor: 09_gtk_editor.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $(GTK_CFLAGS) $< -o $@ $(GTK_LIBS) $(LDLIBS)

$(CGI_TARGET): ../cgi/echo.c | www/cgi-bin
	$(CC) $(CFLAGS) $< -o $@ $(LDLIBS)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

www/cgi-bin:
	mkdir -p www/cgi-bin

list:
	@echo "실행 파일:"
	@ls -1 $(BIN_DIR) 2>/dev/null || echo "  (없음)"
	@echo "CGI:"
	@ls -1 www/cgi-bin 2>/dev/null || echo "  (없음)"
	@echo "GTK+ 3: $(if $(strip $(GTK_LIBS)),사용 가능,불가능 - sudo apt install -y libgtk-3-dev)"

clean:
	rm -rf $(BIN_DIR)
	rm -f $(CGI_TARGET)

test: all
	bash ../tests/run_all.sh

screenshots: gtk
	bash ../tests/gtk_screenshot.sh
