# PlatformIO pre-script: shortens the include paths of the Arduino framework
# on the compiler command line.
#
# The framework adds about 200 include paths of about 130 characters each. On
# Windows, the command line is limited to 32767 characters: with the WiFi and
# WebServer libraries, the build fails with "CreateProcess: No such file or
# directory". Paths inside the framework are given relative to one prefix
# instead (-iprefix <framework>/ then -iwithprefixbefore <path>), in the same
# order, which GCC searches exactly like -I.

Import("env")

framework_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")


def _normalize(path):
    return path.replace("\\", "/").rstrip("/")


if framework_dir:
    prefix = _normalize(framework_dir) + "/"
    prefix_lower = prefix.lower()
    env["_CPPINCFLAGS_FULL"] = env["_CPPINCFLAGS"]

    def short_include_flags(target, source, env, for_signature):
        # One list of arguments: a path with a space (ESP Rotary) stays whole.
        lines = env.subst_list("$_CPPINCFLAGS_FULL", target=target, source=source)
        flags = [str(flag) for flag in lines[0]] if lines else []
        result = []
        shortened = False
        for flag in flags:
            path = _normalize(flag[2:]) if flag.startswith("-I") else ""
            if path.lower().startswith(prefix_lower):
                result += ["-iwithprefixbefore", path[len(prefix):]]
                shortened = True
            else:
                result.append(flag)
        if shortened:
            result = ["-iprefix", prefix] + result
        # A list: SCons passes each item as one argument, quoted if needed.
        return result

    env["_CPPINCFLAGS"] = short_include_flags
