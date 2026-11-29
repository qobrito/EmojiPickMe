# Sourced after linuxdeploy-plugin-gtk.sh, which forces GTK_THEME (breaks the app's
# dark-theme toggle) and GDK_BACKEND=x11 (breaks wlr-layer-shell) -> restore the user's
# values; also make the bundled wl-copy visible.
if [ -n "$_EPM_THEME_SET" ]; then export GTK_THEME="$_EPM_THEME"; else unset GTK_THEME; fi
if [ -n "$_EPM_BACKEND_SET" ]; then export GDK_BACKEND="$_EPM_BACKEND"; else unset GDK_BACKEND; fi
unset _EPM_THEME_SET _EPM_THEME _EPM_BACKEND_SET _EPM_BACKEND
export PATH="$APPDIR/usr/bin:$PATH"
