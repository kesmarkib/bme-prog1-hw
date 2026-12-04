#include <math.h>
#include <png.h>
#include <pngconf.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// for debugging purposes
int zero_counter = 0;

typedef struct character_set {
  char *characters;
  int length;
} character_set;

typedef struct pixel_value {
  int R, G, B;
} pixel_value;

typedef struct {
  const char *name;
  const char *ansi;
  int r, g, b;
} terminal_color;

static const terminal_color colors[] = {{"Black", "\033[0;30m", 0, 0, 0},
                                        {"Red", "\033[0;31m", 170, 0, 0},
                                        {"Green", "\033[0;32m", 0, 170, 0},
                                        {"Yellow", "\033[0;33m", 170, 85, 0},
                                        {"Blue", "\033[0;34m", 0, 0, 170},
                                        {"Purple", "\033[0;35m", 170, 0, 170},
                                        {"Cyan", "\033[0;36m", 0, 170, 170},
                                        {"White", "\033[0;37m", 170, 170, 170}};

int closest_color(pixel_value p) {
  int best = 0;
  long best_distance = -1;

  for (int i = 0; i < 8; i++) {
    long dr = p.R - colors[i].r;
    long dg = p.G - colors[i].g;
    long db = p.B - colors[i].b;
    long distance = dr * dr + dg * dg + db * db;

    if (best_distance < 0 || distance < best_distance) {
      best_distance = distance;
      best = i;
    }
  }

  return best;
}

void update_character_set(char *set) {
  FILE *fp = fopen("character_set.txt", "w");
  fprintf(fp, set);
  fclose(fp);
}

float linearize_sRGB(float c) {
  if (c <= 0.04045) {
    return c / 12.92;
  } else {
    return pow(((c + 0.055) / 1.055), 2.4);
  }
}

float calc_luminance_RGB(pixel_value p) {
  float vR = p.R / 255.0;
  float vG = p.G / 255.0;
  float vB = p.B / 255.0;

  return (0.2126 * linearize_sRGB(vR) + 0.7152 * linearize_sRGB(vG) +
          0.0722 * linearize_sRGB(vB));
}

// find the smallest and largest non zero luminance values
void find_luminance_range(int height, int width, float *l_min, float *l_max,
                          png_bytep *row_pointers, int bytes_per_pixel) {
  float lum_min = 0, lum_max = 0;

  for (int i = 0; i < height; i++) {
    for (int j = 0; j < width; j++) {
      pixel_value p;
      p.R = row_pointers[i][j * bytes_per_pixel + 0];
      p.G = row_pointers[i][j * bytes_per_pixel + 1];
      p.B = row_pointers[i][j * bytes_per_pixel + 2];

      float L = calc_luminance_RGB(p);

      if (L > lum_max) {
        lum_max = L;
      }

      if (L != 0) {
        if (lum_min == 0 || lum_min > L) {
          lum_min = L;
        }
      }
    }
  }

  *l_min = lum_min;
  *l_max = lum_max;
}

char luminance_to_ascii(float L, float l_min, float l_max, character_set c) {
  if (L != 0) {
    float range = l_max - l_min;

    for (int i = 1; i < (c.length); i++) {

      // see documentation for this
      // odd
      float o = l_min + (range / ((c.length - 1) * 2)) * (2 * i - 1);

      if (L < o) {
        return c.characters[i - 1];
      }
    }

    return c.characters[c.length - 1];

  } else {
    zero_counter++;
    return ' ';
  }
}

#define SIGNATURE_BYTES_TO_CHECK 8
int is_png(char *file_name) {

  FILE *fp = fopen(file_name, "rb");

  if (!fp) {
    return 1;
  }

  unsigned char header[SIGNATURE_BYTES_TO_CHECK];
  if (fread(header, 1, SIGNATURE_BYTES_TO_CHECK, fp) <
      SIGNATURE_BYTES_TO_CHECK) {
    fclose(fp);
    return 1;
  }
  fclose(fp);
  return !png_sig_cmp(header, 0, SIGNATURE_BYTES_TO_CHECK);
}

int read_png(char *file_name, char *output_name, int colorized,
             character_set c) {

  FILE *fp = fopen(file_name, "rb");

  if (!fp) {
    return 1;
  }

  png_structp png_ptr =
      png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);

  if (png_ptr == NULL) {
    fclose(fp);
    printf("Error reading file (png_ptr == NULL).\n");
    return 3;
  }

  png_infop info_ptr = png_create_info_struct(png_ptr);
  if (!info_ptr) {
    png_destroy_read_struct(&png_ptr, (png_infopp)NULL, (png_infopp)NULL);
    printf("Error reading file (No info_ptr).\n");
    return 3;
  }

  png_infop end_info = png_create_info_struct(png_ptr);
  if (!end_info) {
    png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)NULL);
    printf("Error reading file (No end_info).\n");
    return 3;
  }

  if (setjmp(png_jmpbuf(png_ptr))) {
    png_destroy_read_struct(&png_ptr, &info_ptr, &end_info);
    fclose(fp);
    printf("Error reading file (?).\n");
    return 3;
  }

  png_init_io(png_ptr, fp);

  png_read_png(png_ptr, info_ptr, PNG_TRANSFORM_STRIP_16, NULL);
  png_bytep *row_pointers = png_get_rows(png_ptr, info_ptr);

  png_uint_32 width, height;
  int bit_depth, color_type, channels;

  width = png_get_image_width(png_ptr, info_ptr);
  height = png_get_image_height(png_ptr, info_ptr);

  bit_depth = png_get_bit_depth(png_ptr, info_ptr);
  color_type = png_get_color_type(png_ptr, info_ptr);
  channels = png_get_channels(png_ptr, info_ptr);

  int bytes_per_pixel = channels;
  // could be expanded to handle png's of bit depth '16'

  float lum_min, lum_max;
  find_luminance_range(height, width, &lum_min, &lum_max, row_pointers,
                       bytes_per_pixel);
  // for debugging: printf("\nFloats: %f %f\n", lum_min, lum_max);

  FILE *sfp = fopen(output_name, "w");

  for (int i = 0; i < height; i++) {
    for (int j = 0; j < width; j++) {
      pixel_value p;
      p.R = row_pointers[i][j * bytes_per_pixel + 0];
      p.G = row_pointers[i][j * bytes_per_pixel + 1];
      p.B = row_pointers[i][j * bytes_per_pixel + 2];

      float L = calc_luminance_RGB(p);

      if (!colorized) {
        for (int k = 0; k < 2; k++)
          fprintf(sfp, "%c", luminance_to_ascii(L, lum_min, lum_max, c));
      } else {
        int index = closest_color(p);
        for (int k = 0; k < 2; k++)
          fprintf(sfp, "%s%c\033[0m", colors[index].ansi,
                  luminance_to_ascii(L, lum_min, lum_max, c));
      }
    }
    fprintf(sfp, "\n");
  }

  zero_counter /= 2;

  double zero_percent = 0.0;
  if (height != 0 && width != 0) {
    zero_percent = 100.0 * zero_counter / ((double)height * width);
  }

  printf("percentage of 0 pixels: %.2f%%\n"
         "height: %u, width: %u, zero_counter: %d\n",
         zero_percent, (unsigned)height, (unsigned)width, zero_counter);

  fclose(sfp);
  fclose(fp);
  return 0;
}

int main(int argc, char *argv[]) {

  if (argc < 2) {
    printf("No parameters provided.\n");
    return 2;
  }

  if (strcmp(argv[1], "update_character_set") == 0) {

    if (argc >= 3) {
      update_character_set(argv[2]);
    } else {
      printf("Not enough parameters");
      return 2;
    }
  } else {
    char *file_name = argv[1];

    int colorized = 0;
    char colorized_input;
    printf("Should the output be colorized? [y/N]: ");
    scanf("%c", &colorized_input);

    int width, height;
    printf("What should the new width and height of the image be? (It is "
           "recommended for the image to becompressed before processing "
           "because characters take up a lot of screenspace therefore it's "
           "hard to display.) For the aspect ratio to be kept set height to "
           "-1. [width height]: ");
    scanf("%d %d", &width, &height);

    char command[1024];
    char new_file_name[64];
    sprintf(new_file_name, "buffer/%d.png", rand());
    sprintf(command, "ffmpeg -i %s -vf scale=%d:%d %s", file_name, width,
            height, new_file_name);

    printf("%s", command);
    int status = system(command);

    if (!is_png(new_file_name)) {
      printf("File to be processed isn't a PNG.\n");
      return 2;
    }

    char *output_name = "output.txt";
    if (argv[2]) {
      output_name = argv[2];
    }

    if (colorized_input == 'y') {
      colorized = 1;
    }

    character_set c;

    FILE *fp = fopen("character_set.txt", "r");
    if (!fp) {
      return 1;
    }
    // max size of the character_set string is 128 characters including the '\0'
    char *str = (char *)malloc(sizeof(char) * 128);
    fscanf(fp, "%s", str);
    int l = strlen(str);
    c.characters = (char *)malloc(sizeof(char) * l);
    c.length = l;
    for (int i = 0; i < l; i++) {
      c.characters[i] = str[i];
    }
    free(str);

    read_png(new_file_name, output_name, colorized, c);

    free(c.characters);
    // system("rm buffer/*");
  }

  return 0;
}
