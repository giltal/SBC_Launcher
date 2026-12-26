#!/usr/bin/env python3
"""Writes sdk/runtime/gl_calls.c from the standard headers in sdk/include: every function of OpenGL ES 2.0 and of
OpenGL 1.0 to 2.1 as a small forwarder. Run it again only if those headers change.

A forwarder asks the GPU interface for the real function on its first call. Those an app does not call are left out by
the linker (--gc-sections), so an app links to nothing but the C library, whichever of the two headers it uses."""
import os
import re

SDK = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read(name):
    with open(os.path.join(SDK, "include", name), encoding="utf-8") as f:
        return re.sub(r"/\*.*?\*/", " ", f.read(), flags=re.S)


PROTO = re.compile(r"\b(?:GL_APICALL|GLAPI)\s+([\w\s*]+?)\s*\b(?:GL_?)?APIENTRY\s+(gl\w+)\s*\(([^;]*)\)\s*;")
PLAIN = {"void": "void", "GLenum": "unsigned", "GLboolean": "unsigned char", "GLbitfield": "unsigned", "GLbyte": "signed char",
         "GLshort": "short", "GLint": "int", "GLsizei": "int", "GLubyte": "unsigned char", "GLushort": "unsigned short",
         "GLuint": "unsigned", "GLfloat": "float", "GLclampf": "float", "GLdouble": "double", "GLclampd": "double",
         "GLintptr": "long", "GLsizeiptr": "long"}


def plain(t):
    """The type as the calling convention sees it, so that the file needs no GL header"""
    if "*" in t or "[" in t:
        return "void *"
    words = [w for w in t.split() if w != "const"]
    if len(words) > 1:
        words = words[:-1]                           # the parameter's name
    return PLAIN[words[0]]


def main():
    glext = read("GL/glext.h")
    glext = glext[:glext.index("#ifndef GL_VERSION_3_0")]
    calls = {}
    for text in (read("GLES2/gl2.h"), read("GL/gl.h"), glext):
        for ret, name, args in PROTO.findall(text):
            if re.search(r"(ARB|EXT|MESA|OES|ATI|NV)$", name):
                continue                             # an extension: ask papp_gpu()->get_proc() for it
            args = [] if args.strip() in ("void", "") else [plain(a.strip()) for a in args.split(",")]
            calls.setdefault(name, (plain(ret.strip() + " x"), args))
    out = ["/* Made by sdk/tools/gl_calls.py: do not edit. OpenGL ES 2.0 and OpenGL 1.0 to 2.1, passed on to the launcher. */",
           '#include "papp/gpu.h"', '#include "papp/papp.h"',
           "static void *find(const char *name)", "{", "\tconst papp_if_gpu_t *g = papp_gpu();", "\tvoid *p = g ? (void *)g->get_proc(name) : 0;",
           '\tif (!p) { papp_log("%s: this launcher has no such OpenGL function\\n", name); papp_exit(1); }', "\treturn p;", "}",
           "#define F(ret, name, args, pass, back) __attribute__((visibility(\"hidden\"))) ret name args { static void *p; if (!p) p = find(#name); back ((ret (*) args)p) pass; }"]
    for name in sorted(calls):
        ret, args = calls[name]
        decl = ", ".join(f"{t}{'' if t.endswith('*') else ' '}{chr(97 + i)}" for i, t in enumerate(args)) or "void"
        out.append(f"F({ret}, {name}, ({decl}), ({', '.join(chr(97 + i) for i in range(len(args)))}), {'' if ret == 'void' else 'return'})")
    with open(os.path.join(SDK, "runtime", "gl_calls.c"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    es2 = {n for _, n, _ in PROTO.findall(read("GLES2/gl2.h"))}
    print(f"{len(calls)} functions, {len(es2 & set(calls))} of them in OpenGL ES 2.0")


if __name__ == "__main__":
    main()
