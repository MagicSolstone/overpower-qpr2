/* Runs memory_probe.c inside an Android app's process, which is where the game
 * would be, and returns what it printed. */
#include <fcntl.h>
#include <jni.h>
#include <stdio.h>
#include <unistd.h>

int probe_main(void);

JNIEXPORT jstring JNICALL
Java_org_overpower_memoryprobe_Probe_run(JNIEnv *env, jclass type, jstring path)
{
    char text[8192];
    const char *file = (*env)->GetStringUTFChars(env, path, NULL);
    int out, before;
    ssize_t n;

    (void)type;
    out = open(file, O_RDWR | O_CREAT | O_TRUNC, 0600);
    (*env)->ReleaseStringUTFChars(env, path, file);
    if (out < 0) return (*env)->NewStringUTF(env, "Could not write the report.");
    fflush(stdout);
    before = dup(1);
    dup2(out, 1);
    probe_main();
    fflush(stdout);
    dup2(before, 1);
    close(before);
    lseek(out, 0, SEEK_SET);
    n = read(out, text, sizeof text - 1);
    close(out);
    text[n > 0 ? n : 0] = 0;
    return (*env)->NewStringUTF(env, text);
}
