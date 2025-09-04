/**
 * @file clargparse.c
 * @brief A parser that reads the command line arguments for a program and loads them into a JSON format.
 *        The parser takes a schema CSV file to determine format.
 * @version 0.1
 * @date 2025-08-31
 *
 * @copyright Copyright (c) 2025
 *
 */

#include <stdio.h>
#include <stdlib.h>

#include <stdarg.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>

/* ---------- Macros ---------- */
/** Schema format: type,internalName,shortName,longName,required,default */
#define SCHEMA_FIELDS 6

#ifdef _MSC_VER
#define strdup _strdup
#endif

/* ---------- Types ---------- */
/**
 * @brief An enum denoting the types of command line arguments that can be parsed.
 */
typedef enum
{
   ARG_FLAG,
   ARG_STRING,
   ARG_INT,
   ARG_FLOAT,
   ARG_POSITIONAL,
   ARG_REST
} ArgType;

/**
 * @brief An argument specification that contains its:
 * type,
 * internal accessible name,
 * short name,
 * long name,
 * whether it is required,
 * its default value,
 * whether it has been seen yet,
 * its string value,
 * any rest values (if it's a rest array),
 * the rest count,
 * and the rest capacity.
 */
typedef struct
{
   ArgType type;
   char *name;
   char short_opt; // 0 if none
   char *long_opt; // NULL if none (stored with leading "--" in schema)
   int required;
   char *default_val; // default as string (if applicable)
   int was_seen;
   // parsed values (store as strings)
   char *value;      // for string/int/float/positional single
   char **rest_vals; // for rest array
   int rest_count, rest_cap;
} ArgSpec;

/**
 * @brief An argument schema that contains:
 * all the argument specifications given,
 * the specification count,
 * the specification capacity,
 * the positional argument count,
 * and the index of the rest arguments, or -1 if there are none.
 */
typedef struct
{
   ArgSpec *specs;
   int spec_count, spec_cap;
   int positional_count; // number of positional specs in order of appearance
   int rest_index;       // -1 if none
} ArgSchema;

/* ---------- Declarations ---------- */
static void fatal_oom(void);
static int has_prefix(const char *str, const char *pref);
static char *trim(char *str);

static void json_escape_and_print(const char *str);
static void printf_error_json(const char *fmt, ...);

static void init_schema(ArgSchema *schema);
static void free_schema(ArgSchema *schema);
static void add_spec_to_schema(ArgSpec spec, ArgSchema *schema);
static void init_spec_defaults(ArgSpec *spec);
static void push_rest_val(ArgSpec *spec, const char *val);
static void validate_schema(const ArgSchema *schema);

static ArgType parse_arg_type(const char *token);
static int split_csv_keep_empty(char *line, char *fields[SCHEMA_FIELDS]);
static void load_schema_file(const char *path, ArgSchema *schema);
static ArgSpec *find_spec_by_opt(ArgSchema *schema, const char *opt);
static int looks_like_option(const char *arg);
static int parse_int(const char *str, long *out);
static int parse_float(const char *str, double *out);

/* ---------- Utils ---------- */
/**
 * @brief Exit the program and log a fatal OOM error.
 *
 */
static void fatal_oom(void)
{
   fprintf(stderr, "out of memory\n");
   exit(2);
}

/**
 * @brief Determine if a string has a certain prefix.
 *
 * @param str  String to check
 * @param pref Prefix to check
 * @return Whether the string has the given prefix
 */
static int has_prefix(const char *str, const char *pref)
{
   size_t n = strlen(pref);
   return strncmp(str, pref, n) == 0;
}

/**
 * @brief Trim the whitespace from the front and end of a string.
 *
 * @param str String to strip
 * @return Striped string
 */
static char *trim(char *str)
{
   while (isspace((unsigned char)*str))
      str++;

   if (*str == '\0')
      return str;

   char *end = str + strlen(str) - 1;
   while (end > str && (isspace((unsigned char)*end)))
      *end-- = 0;

   return str;
}

/**
 * @brief Escape a JSON string and print it.
 *
 * @param str JSON string
 */
static void json_escape_and_print(const char *str)
{
   putchar('"');
   for (const unsigned char *ptr = (const unsigned char *)str; *ptr; ptr++)
   {
      unsigned char c = *ptr;
      if (c == '"' || c == '\\')
      {
         putchar('\\');
         putchar(c);
      }
      else if (c == '\b')
         printf("\\b");
      else if (c == '\f')
         printf("\\f");
      else if (c == '\n')
         printf("\\n");
      else if (c == '\r')
         printf("\\r");
      else if (c == '\t')
         printf("\\t");
      else if (c < 0x20)
         printf("\\u%04x", c);
      else
         putchar(c);
   }
   putchar('"');
}

/**
 * @brief Format and print an error JSON.
 *
 * @param fmt Format string
 * @param ... Formatting arguments
 */
static void printf_error_json(const char *fmt, ...)
{
   char msg_buf[512];

   va_list args;
   va_start(args, fmt);
   vsnprintf(msg_buf, sizeof(msg_buf), fmt, args);
   va_end(args);

   printf("{\"ok\":false,\"error\":");
   json_escape_and_print(msg_buf);
   fputs("}\n", stdout);
}

/* ---------- Schema ---------- */
/**
 * @brief Initialize a schema.
 *
 * @param schema - Pointer to the schema
 */
static void init_schema(ArgSchema *schema)
{
   schema->specs = NULL;
   schema->spec_count = schema->spec_cap = 0;
   schema->positional_count = 0;
   schema->rest_index = -1;
}

/**
 * @brief Free a schema from memory.
 *
 * @param schema Schema to free
 */
static void free_schema(ArgSchema *schema)
{
   if (!schema || !schema->specs)
      return;

   for (int i = 0; i < schema->spec_count; ++i)
   {
      ArgSpec *spec = &schema->specs[i];
      free(spec->name);
      free(spec->long_opt);
      free(spec->default_val);
      free(spec->value);
      for (int rest = 0; rest < spec->rest_count; ++rest)
         free(spec->rest_vals[rest]);
      free(spec->rest_vals);
   }

   free(schema->specs);
   schema->specs = NULL;
   schema->spec_count = schema->spec_cap = 0;
}

/**
 * @brief Add a spec to a schema.
 *
 * @param spec   Spec to add
 * @param schema Schema to add the spec to
 */
static void add_spec_to_schema(ArgSpec spec, ArgSchema *schema)
{
   if (schema->spec_count == schema->spec_cap)
   {
      // raise spec cap if needed
      schema->spec_cap = schema->spec_cap ? schema->spec_cap * 2 : 16;
      schema->specs = (ArgSpec *)realloc(schema->specs, schema->spec_cap * sizeof(ArgSpec));
      if (!schema->specs)
         fatal_oom();
   }
   schema->specs[schema->spec_count++] = spec;
}

/**
 * @brief Initialize a spec with default values.
 *
 * @param spec Pointer to the spec
 */
static void init_spec_defaults(ArgSpec *spec)
{
   spec->was_seen = 0;
   spec->value = NULL;
   spec->rest_vals = NULL;
   spec->rest_count = 0;
   spec->rest_cap = 0;
}

/**
 * @brief Push a value to the rest array of a spec.
 *
 * @param spec Spec to push to
 * @param val  Value to push
 */
static void push_rest_val(ArgSpec *spec, const char *val)
{
   if (spec->rest_count == spec->rest_cap)
   {
      // increase cap if needed
      spec->rest_cap = spec->rest_cap ? spec->rest_cap * 2 : 8;
      spec->rest_vals = (char **)realloc(spec->rest_vals, spec->rest_cap * sizeof(char *));
      if (!spec->rest_vals)
         fatal_oom();
   }
   spec->rest_vals[spec->rest_count++] = strdup(val);
}

static void validate_schema(const ArgSchema *schema)
{
   for (int i = 0; i < schema->spec_count; ++i)
   {
      const ArgSpec *spec = &schema->specs[i];

      if (!spec->name || !*spec->name)
      {
         printf_error_json("schema: empty name");
         exit(2);
      }

      if (spec->type == ARG_FLAG && spec->required)
      {
         printf_error_json("schema: 'flag' cannot be required");
         exit(2);
      }

      for (int j = i + 1; j < schema->spec_count; ++j)
      {
         const ArgSpec *spec2 = &schema->specs[j];

         if (strcmp(spec->name, spec2->name) == 0)
         {
            printf_error_json("schema: duplicate name: %s", spec->name);
            exit(2);
         }

         if (spec->short_opt && spec->short_opt == spec2->short_opt)
         {
            printf_error_json("schema: duplicate short option: -%c", spec->short_opt);
            exit(2);
         }

         if (spec->long_opt && spec2->long_opt && strcmp(spec->long_opt, spec2->long_opt) == 0)
         {
            printf_error_json("schema: duplicate long option: %s", spec->long_opt);
            exit(2);
         }
      }
   }
}

/* ---------- CSV Schema ---------- */
/**
 * @brief Parse the type of an argument from a token.
 *
 *
 * @param token String token to parse
 * @return The argument type of the token
 */
static ArgType parse_arg_type(const char *token)
{
   if (strcmp(token, "flag") == 0)
      return ARG_FLAG;
   if (strcmp(token, "string") == 0)
      return ARG_STRING;
   if (strcmp(token, "int") == 0)
      return ARG_INT;
   if (strcmp(token, "float") == 0)
      return ARG_FLOAT;
   if (strcmp(token, "positional") == 0)
      return ARG_POSITIONAL;
   if (strcmp(token, "rest") == 0)
      return ARG_REST;
   printf_error_json("invalid type in schema: %s", token);
   exit(2);
}

/**
 * @brief Split a csv line and keep empty fields.
 *
 * @param line   Line to split by commas
 * @param fields Array to store the fields in
 * @return The number of values present in the line
 */
static int split_csv_keep_empty(char *line, char *fields[SCHEMA_FIELDS])
{
   int count = 0;
   char *ptr = line;
   char *start = line;

   while (*ptr && count < SCHEMA_FIELDS - 1)
   {
      if (*ptr == ',')
      {
         *ptr = '\0';
         fields[count++] = trim(start);
         start = ptr + 1;
      }
      ++ptr;
   }
   fields[count++] = trim(start); // last field (may be empty)
   return count;
}

/**
 * @brief Load a schema from a file.
 *
 * @param path   Path to the schema file
 * @param schema Pointer to the schema
 */
static void load_schema_file(const char *path, ArgSchema *schema)
{
   FILE *file = fopen(path, "rb");
   if (!file)
   {
      printf_error_json("could not open schema file");
      exit(2);
   }

   char line_buf[4096];
   while (fgets(line_buf, sizeof(line_buf), file))
   {
      char *line = trim(line_buf);
      // empty or comment
      if (*line == '\0' || *line == '#')
         continue;

      // split by commas into up to 6 fields
      // (native CSV has no quoting support)
      char *fields[SCHEMA_FIELDS] = {0};
      int field_count = split_csv_keep_empty(line, fields);

      if (field_count < 2)
      {
         printf_error_json("schema line must contain at least type,name");
         exit(2);
      }

      ArgSpec spec;
      memset(&spec, 0, sizeof(spec));
      init_spec_defaults(&spec);
      spec.type = parse_arg_type(fields[0]);
      spec.name = strdup(fields[1]);

      // short opt
      spec.short_opt = 0;
      if (field_count >= 3 && fields[2] && fields[2][0])
      {
         if (strlen(fields[2]) != 1)
         {
            printf_error_json("short option must be one letter");
            exit(2);
         }

         spec.short_opt = fields[2][0];
      }

      // long opt
      spec.long_opt = NULL;
      if (field_count >= 4 && fields[3] && fields[3][0])
      {
         if (!has_prefix(fields[3], "--"))
         {
            printf_error_json("long option must start with \"--\"");
            exit(2);
         }

         spec.long_opt = strdup(fields[3]);
      }

      // required
      spec.required = 0;
      if (field_count >= 5 && fields[4] && fields[4][0])
      {
         spec.required = (strcmp(fields[4], "true") == 0);
      }

      // default value
      spec.default_val = NULL;
      if (field_count >= 6 && fields[5] && fields[5][0])
      {
         spec.default_val = strdup(fields[5]);
      }

      if (spec.type == ARG_POSITIONAL)
      {
         schema->positional_count++;
      }
      if (spec.type == ARG_REST)
      {
         if (schema->rest_index != -1)
         {
            printf_error_json("only one 'rest' allowed");
            exit(2);
         }

         schema->rest_index = schema->spec_count;
      }

      add_spec_to_schema(spec, schema);
   }

   fclose(file);
}

/* ---------- Lookup ---------- */
/**
 * @brief Find a spec by its option name.
 *
 * @param schema Schema pointer
 * @param arg    Argument name to search by
 * @return The spec corresponding to the argument name, or NULL if it does not exist
 */
static ArgSpec *find_spec_by_opt(ArgSchema *schema, const char *opt)
{
   if (has_prefix(opt, "--"))
   {
      for (int i = 0; i < schema->spec_count; ++i)
      {
         if (schema->specs[i].long_opt && strcmp(schema->specs[i].long_opt, opt) == 0)
         {
            return &schema->specs[i];
         }
      }
      return NULL;
   }
   else if (has_prefix(opt, "-") && opt[1] && !opt[2])
   {
      char c = opt[1];
      for (int i = 0; i < schema->spec_count; ++i)
      {
         if (schema->specs[i].short_opt == c)
            return &schema->specs[i];
      }
      return NULL;
   }
   return NULL;
}

/**
 * @brief Determine whether a string is option-like (resembling an option).
 *
 * @param str String to check
 * @return Whether the string is option-like
 */
static int looks_like_option(const char *str)
{
   return (has_prefix(str, "--") || (has_prefix(str, "-") && str[1] && !isdigit((unsigned char)str[1])));
}

/* ---------- Parsing ---------- */
/**
 * @brief Parse an int from the string into the output.
 *
 * @param str String to parse
 * @param out Output to place the int in
 * @return Whether this operation was successful
 */
static int parse_int(const char *str, long *out)
{
   char *end = NULL;
   long val = strtol(str, &end, 10);

   if (!str[0] || *end)
      return 0;

   *out = val;
   return 1;
}

/**
 * @brief Parse a float from the string into the output.
 *
 * @param str - String to parse
 * @param out - Output to place the float in
 * @return Whether this operation was successful
 */
static int parse_float(const char *str, double *out)
{
   char *end = NULL;
   double val = strtod(str, &end);

   if (!str[0] || *end)
      return 0;

   *out = val;
   return 1;
}

/* ---------- Main ---------- */
int main(int argc, char **argv)
{
   // clargparse --schema <file> -- [args to parse...]
   const char *schema_path = NULL;
   int sep_index = -1;

   for (int i = 1; i < argc; i++)
   {
      if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0)
      {
         fputs("Usage: clargparse --schema <file> -- [args...]\n"
               "Emits JSON to stdout.\n",
               stdout);
         return 0;
      }
      else if (strcmp(argv[i], "--schema") == 0 && i + 1 < argc)
      {
         schema_path = argv[++i];
      }
      else if (strcmp(argv[i], "--") == 0)
      {
         sep_index = i;
         break;
      }
   }

   if (!schema_path)
   {
      printf_error_json("missing --schema <file> cli argument");
      return 1;
   }
   if (sep_index < 0 || sep_index + 1 >= argc)
   {
      printf_error_json("provide args to parse after --");
      return 1;
   }

   ArgSchema schema;
   init_schema(&schema);
   load_schema_file(schema_path, &schema);
   validate_schema(&schema);

   // parse
   int i = sep_index + 1;
   int pos_assigned = 0;
   int stop = 0;

   for (; i < argc; ++i)
   {
      const char *arg = argv[i];

      if (!stop && strcmp(arg, "--") == 0)
      {
         stop = 1; // stop opt parsing, remaining are positionals/rest
         continue;
      }

      if (!stop && looks_like_option(arg))
      {
         // long opts, supports --opt value and --opt=value
         if (has_prefix(arg, "--"))
         {
            const char *equals_sign = strchr(arg, '=');
            char *long_key_copy = NULL;
            const char *attached_val = NULL;

            if (equals_sign)
            {
               size_t key_len = (size_t)(equals_sign - arg);
               long_key_copy = (char *)malloc(key_len + 1);
               if (!long_key_copy)
                  fatal_oom();

               memcpy(long_key_copy, arg, key_len);
               long_key_copy[key_len] = '\0';
               attached_val = equals_sign + 1;
            }

            ArgSpec *spec = find_spec_by_opt(&schema, equals_sign ? long_key_copy : arg);
            free(long_key_copy);
            if (!spec)
            {
               printf_error_json("unknown option: %s", arg);
               free_schema(&schema);
               return 1;
            }

            spec->was_seen = 1;
            if (spec->type == ARG_FLAG)
            {
               if (attached_val && *attached_val)
               {
                  printf_error_json("flag takes no value: %s", arg);
                  free_schema(&schema);
                  return 1;
               }

               spec->value = strdup("true");
               continue;
            }

            const char *val_text = attached_val;
            if (!val_text)
            {
               if (i + 1 >= argc)
               {
                  printf_error_json("missing value for option: %s", arg);
                  free_schema(&schema);
                  return 1;
               }

               val_text = argv[++i];
            }

            if (spec->type == ARG_INT)
            {
               long dummy;
               if (!parse_int(val_text, &dummy))
               {
                  printf_error_json("invalid int for %s", spec->name);
                  free_schema(&schema);
                  return 1;
               }
            }
            else if (spec->type == ARG_FLOAT)
            {
               double dmy;
               if (!parse_float(val_text, &dmy))
               {
                  printf_error_json("invalid float for %s", spec->name);
                  free_schema(&schema);
                  return 1;
               }
            }
            else if (spec->type != ARG_STRING)
            {
               printf_error_json("option type not allowed here: %s", arg);
               free_schema(&schema);
               return 1;
            }
            spec->value = strdup(val_text);
            continue;
         }

         // short opts
         size_t arg_len = strlen(arg);
         if (arg_len > 2)
         {
            // cluster like -abc, only flags allowed
            for (size_t j = 1; j < arg_len; ++j)
            {
               char subopt[3] = {'-', arg[j], '\0'};

               ArgSpec *spec = find_spec_by_opt(&schema, subopt);
               if (!spec)
               {
                  printf_error_json("unknown option: -%c", arg[j]);
                  free_schema(&schema);
                  return 1;
               }

               if (spec->type != ARG_FLAG)
               {
                  printf_error_json("option -%c requires a value; clusters can only contain flags", arg[j]);
                  free_schema(&schema);
                  return 1;
               }

               spec->was_seen = 1;
               spec->value = strdup("true");
            }

            continue;
         }

         // non-cluster short opt
         ArgSpec *spec = find_spec_by_opt(&schema, arg);
         if (!spec)
         {
            printf_error_json("unknown option: %s", arg);
            free_schema(&schema);
            return 1;
         }

         spec->was_seen = 1;

         if (spec->type == ARG_FLAG)
         {
            // set true
            spec->value = strdup("true");
            continue;
         }

         // needs a value
         if (i + 1 >= argc)
         {
            printf_error_json("missing value for option: %s", arg);
            free_schema(&schema);
            return 1;
         }

         const char *val = argv[++i];
         // type checks
         if (spec->type == ARG_INT)
         {
            long dummy;
            if (!parse_int(val, &dummy))
            {
               printf_error_json("invalid int for %s", spec->name);
               free_schema(&schema);
               return 1;
            }
         }
         else if (spec->type == ARG_FLOAT)
         {
            double dmy;
            if (!parse_float(val, &dmy))
            {
               printf_error_json("invalid float for %s", spec->name);
               free_schema(&schema);
               return 1;
            }
         }
         else if (spec->type != ARG_STRING)
         {
            printf_error_json("option type not allowed here: %s", arg);
            free_schema(&schema);
            return 1;
         }

         spec->value = strdup(val);
         continue;
      }

      // positional/rest
      // assign to next positional if any remain
      int assigned = 0;
      for (int k = 0, seen_pos = 0; k < schema.spec_count; ++k)
      {
         if (schema.specs[k].type == ARG_POSITIONAL)
         {
            if (seen_pos == pos_assigned)
            {
               schema.specs[k].value = strdup(arg);
               schema.specs[k].was_seen = 1;
               pos_assigned++;
               assigned = 1;
               break;
            }
            seen_pos++;
         }
      }

      if (!assigned)
      {
         // shove into rest
         if (schema.rest_index != -1)
         {
            push_rest_val(&schema.specs[schema.rest_index], arg);
         }
         else
         {
            printf_error_json("too many positional arguments");
            free_schema(&schema);
            return 1;
         }
      }
   }

   // apply defaults + check required
   for (int k = 0; k < schema.spec_count; ++k)
   {
      ArgSpec *spec = &schema.specs[k];
      if (!spec->was_seen)
      {
         if (spec->type == ARG_FLAG)
         {
            spec->value = strdup("false"); // default false
         }
         else if (spec->type == ARG_STRING || spec->type == ARG_INT || spec->type == ARG_FLOAT || spec->type == ARG_POSITIONAL)
         {
            if (spec->default_val && *spec->default_val)
               spec->value = strdup(spec->default_val);
            else if (spec->required)
            {
               printf_error_json("missing required argument: %s", spec->name);
               free_schema(&schema);
               return 1;
            }
         }
      }
   }

   // emit JSON
   fputs("{\"ok\":true,\"args\":{", stdout);
   int first = 1;

   for (int k = 0; k < schema.spec_count; ++k)
   {
      ArgSpec *spec = &schema.specs[k];

      if (!first)
         fputc(',', stdout);
      first = 0;

      json_escape_and_print(spec->name);
      fputc(':', stdout);

      switch (spec->type)
      {
      case ARG_FLAG:
         if (spec->value && strcmp(spec->value, "true") == 0)
            fputs("true", stdout);
         else
            fputs("false", stdout);
         break;
      case ARG_INT:
      case ARG_FLOAT:
         if (spec->value && *spec->value)
            fputs(spec->value, stdout);
         else
            fputs("null", stdout);
         break;
      case ARG_STRING:
      case ARG_POSITIONAL:
         if (spec->value)
            json_escape_and_print(spec->value);
         else
            fputs("null", stdout);
         break;
      case ARG_REST:
         fputc('[', stdout);
         for (int r = 0; r < spec->rest_count; r++)
         {
            if (r)
               fputc(',', stdout);
            json_escape_and_print(spec->rest_vals[r]);
         }
         fputc(']', stdout);
         break;
      }
   }

   fputs("}}\n", stdout);

   free_schema(&schema);
   return 0;
}
