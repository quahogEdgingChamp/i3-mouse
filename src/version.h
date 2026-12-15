/* The one place the version number lives (the Makefile reads it too). */
#ifndef I3M_VERSION_H
#define I3M_VERSION_H
#define I3M_VERSION "0.3.0"
/* Where the in-app updaters read the newest release; the environment variable
 * I3M_UPDATE_URL replaces it, for tests against a local copy. */
#define I3M_UPDATE_URL "https://api.github.com/repos/quahogEdgingChamp/i3-mouse/releases/latest"
#endif
