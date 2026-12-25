# The manager of the user started early, with its sockets only (user@1000.service.d/early.conf). Now start the rest.
if [ "$(id -u)" = 1000 ] && [ -n "$XDG_RUNTIME_DIR" ]; then
	systemctl --user start --no-block default.target 2>/dev/null || true
fi
