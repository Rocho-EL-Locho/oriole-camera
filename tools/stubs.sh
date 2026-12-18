#!/bin/sh
# Stubs for the GPU/window libraries that libgoog_pdaf2_core.so lists as NEEDED but does not call in
# the PdafInitialize/PdafFrameToDefocus/PdafDestroy path for the GN1 (RE note K.6e section 8).
# Every function reports its first call on stderr. Usage: stubs.sh <ndk-clang> <target-directory>
set -eu
CC=$1; Z=$2; W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mk() {	# mk <lib> <symbol...>
	lib=$1; shift
	{
		echo '#include <stdio.h>'
		echo 'static void report(const char *n) { fprintf(stderr, "pdaf-stub: %s\n", n); }'
		for s in "$@"; do
			r=0; [ "$s" = eglGetError ] && r=0x3001	# EGL_NOT_INITIALIZED
			echo "long $s(void) { static int n; if (!n++) report(\"$s\"); return $r; }"
		done
	} > "$W/$lib.c"
	"$CC" -shared -fPIC -O2 -Wl,-soname,$lib.so -o "$Z/$lib.so" "$W/$lib.c"
}
mkdir -p "$Z"
mk libEGL eglBindAPI eglChooseConfig eglCreateContext eglCreatePbufferSurface eglDestroyContext \
	eglDestroySurface eglGetCurrentContext eglGetCurrentDisplay eglGetDisplay eglGetError \
	eglGetProcAddress eglInitialize eglMakeCurrent eglQueryString
mk libGLESv2 glAttachShader glBindBuffer glBindFramebuffer glBindTexture glBufferData glBufferSubData \
	glClear glCompileShader glCreateProgram glCreateShader glDeleteBuffers glDeleteFramebuffers \
	glDeleteProgram glDeleteShader glDeleteTextures glFinish glFlush glFramebufferTexture2D \
	glGenBuffers glGenFramebuffers glGenTextures glGetError glGetIntegerv glGetProgramInfoLog \
	glGetProgramiv glGetShaderInfoLog glGetShaderiv glGetString glGetUniformLocation glLinkProgram \
	glShaderSource glTexParameteri glTexSubImage2D glUseProgram glViewport
mk libnativewindow AHardwareBuffer_describe
mk libsync
