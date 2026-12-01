# 최상위 Makefile: c/ 디렉토리의 프로그램을 빌드한다.

.PHONY: all core gtk cgi clean list test screenshots report

all:
	$(MAKE) -C c all

core:
	$(MAKE) -C c core

gtk:
	$(MAKE) -C c gtk

cgi:
	$(MAKE) -C c cgi

list:
	$(MAKE) -C c list

test:
	$(MAKE) -C c test

screenshots:
	$(MAKE) -C c screenshots

report:
	python docs/make_report.py

clean:
	$(MAKE) -C c clean
