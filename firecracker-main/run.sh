#!/usr/bin/env bash
timeout 10 cargo r -- --no-api --config-file ../cfg.yml --no-seccomp
