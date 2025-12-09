#include <stdio.h>
#include <stdlib.h>
#include <immintrin.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

#define FILE_READ_SIZE 128 * (1 << 10)

struct line_info {
	size_t line_number;
	size_t target_line_start;
	size_t target_line_end;
	size_t found_count;
	size_t read_count;
	size_t buff_size;
	size_t buff_idx;
	char *buff;
	char target_line_start_found;
};

int index_from_mask(int n, uint32_t mask) {
	uint32_t selector = 1U << n;
	uint32_t result = _pdep_u32(selector, mask);
	int idx = __builtin_ctz((unsigned int) result);
	return idx;
}

void find_index_manual(struct line_info *info) {
	for (; info->buff_idx < info->buff_size; info->buff_idx++, info->read_count++) {
		if (info->buff[info->buff_idx] == '\n')
			info->found_count++;

		if (info->found_count >= info->line_number && info->target_line_start_found == 0) {
			info->target_line_start_found = 1;
			info->target_line_start = info->read_count + 1;
			info->line_number++;

		} else if (info->found_count >= info->line_number) {
			info->target_line_end = info->read_count - 1;
			size_t last_line_buff_pos = info->buff_idx - 1;
			if (last_line_buff_pos != SIZE_MAX && info->buff[last_line_buff_pos] == '\r')
				info->target_line_end--;
			break;
		}
	}
}

void find_index_smid(struct line_info *info, __m256i target) {
	for (; info->buff_idx < info->buff_size; info->buff_idx+= 32, info->read_count+= 32) {
		if ((info->buff_size - info->buff_idx) < 32) {
			break;
		}
	
		__m256i data = _mm256_loadu_si256((__m256i*) &info->buff[info->buff_idx]);
		__mmask32 mask = _mm256_cmpeq_epi8_mask(data, target);
	
		if (mask == 0)
			continue;
	
		int current_found = __builtin_popcount((unsigned int) mask);
		info->found_count += current_found;
		if (info->found_count >= info->line_number && info->target_line_start_found == 0) {
			info->target_line_start_found = 1;
			int index = index_from_mask(
				info->line_number - (info->found_count - current_found) - 1,
				(uint32_t) mask
			);
			info->target_line_start = info->read_count + index + 1;
			info->line_number++;
		}
		if (info->found_count >= info->line_number) {
			int index = index_from_mask(
				info->line_number - (info->found_count - current_found) - 1,
				(uint32_t) mask
			);
			info->target_line_end = info->read_count + index - 1;
			size_t last_line_buff_pos = info->buff_idx + index - 1;
			if (last_line_buff_pos != SIZE_MAX && info->buff[last_line_buff_pos] == '\r')
				info->target_line_end--;
			break;
		}
	}
}

int find_index(const char* const filename, size_t line_number, char **line, size_t *line_size) {
	FILE *file = fopen(filename, "r");
	if (file == NULL)
		return -1;

	char *buff = malloc(FILE_READ_SIZE);
	if (buff == NULL)
		goto close_file;

	struct line_info info;
	info.line_number = line_number - 1;
	info.target_line_start = 0;
	info.target_line_end = 0;
	info.found_count = 0;
	info.read_count = 0;
	info.buff_idx = 0;
	info.buff = buff;
	info.target_line_start_found = 0;
	if (info.line_number == 0) {
		// First line we only have to find the line end.
		info.target_line_start_found = 1;
		info.target_line_start = 0;
		info.line_number++;
	}
	__m256i target = _mm256_set1_epi8('\n');
	for (;;) {
		info.buff_size = fread(buff, 1, FILE_READ_SIZE, file);
		info.buff_idx = 0;
		if(info.buff_size < FILE_READ_SIZE) {
			if (ferror(file))
				goto clean_buffer;

			if (feof(file) && info.buff_size == 0)
				break;

			if (info.buff_size < 32) {
				find_index_manual(&info);
				break;
			}
		}

		find_index_smid(&info, target);
		if (info.target_line_end != 0)
			break;

		if (info.buff_idx < info.buff_size) {
			find_index_manual(&info);
			break;
		}
	}

	free(buff);
	if (fseek(file, info.target_line_start, SEEK_SET))
		goto close_file;

	if (info.target_line_end == 0)
		// Is the last line
		info.target_line_end = info.read_count - 1;

	size_t buff_size = info.target_line_end - info.target_line_start + 1;
	if (buff_size == 0) {
		*line = NULL;
		*line_size = 0;
		return 0;
	}

	buff = malloc(buff_size);
	if (buff == NULL)
		goto close_file;

	if (fread(buff, 1, buff_size, file) != buff_size) {
		goto clean_buffer;
	}

	*line = buff;
	*line_size = buff_size;
	return 0;
clean_buffer:
	free(buff);
close_file:
	fclose(file);
	return -1;
}

int main(int argc, char** argv) {
	if (argc != 3) {
		fputs("Usage: line [FILE] [LINE_NUMBER]\nOutputs [LINE_NUMBER] of [FILE]\n", stderr);
		return 1;
	}

	int line_number = atoi(argv[2]);
	char *line;
	size_t line_size;
	if (find_index(argv[1], line_number, &line, &line_size)) {
		fprintf(stderr, "error: %s\n", strerror(errno));
		return 1;
	}

	if (line_size > 0) {
		fwrite(line, 1, line_size, stdout);
	}
	putchar('\n');

	free(line);

	return 0;
}
