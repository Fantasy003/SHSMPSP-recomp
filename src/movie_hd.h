#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    SH_MOVIE_WIDTH = 480,
    SH_MOVIE_HEIGHT = 272,
    SH_MOVIE_STRIDE = 512,
    SH_MOVIE_HD_WIDTH = 1920,
    SH_MOVIE_HD_HEIGHT = 1088,
    SH_MOVIE_HD_BYTES = SH_MOVIE_HD_WIDTH * SH_MOVIE_HD_HEIGHT * 4,
};

typedef struct ShHdMovie ShHdMovie;
typedef struct {
    ShHdMovie *clip;
    unsigned index;
} ShHdMovieFrame;

bool sh_movie_hd_open(void);
void sh_movie_hd_close(void);
ShHdMovie *sh_movie_hd_find(const uint8_t header[2048]);
void sh_movie_hd_note(uint32_t address, uint32_t context, ShHdMovie *clip, unsigned index);
void sh_movie_hd_transfer(uint32_t source, uint32_t destination);
void sh_movie_hd_dirty(uint32_t address, uint32_t bytes);
void sh_movie_hd_forget(uint32_t context);
ShHdMovieFrame sh_movie_hd_frame(uint32_t address);
bool sh_movie_hd_decode(ShHdMovieFrame frame, uint8_t *rgba);
