"""clargparse.py

A command line argument parser.
"""

import json
import re
import subprocess
import sys


# ---------- Helpers ---------- #
_TRUE = {"1", "true", "t", "yes", "y", "on"}
_FALSE = {"0", "false", "f", "no", "n", "off"}


def _to_bool(x):
    if isinstance(x, bool):
        return x
    if isinstance(x, (int, float)):
        return bool(x)
    if isinstance(x, str):
        s = x.strip().lower()
        if s in _TRUE:
            return True
        if s in _FALSE:
            return False
    # fallback to python truthiness
    return bool(x)


# ---------- Exceptions ---------- #
class ParseError(Exception):
    """Base for clargparse errors."""

    def __init__(  # pylint: disable=too-many-arguments
        self, message, returncode=None, *, stdout="", stderr="", cmd=None, **data
    ):
        super().__init__(message)
        self.message = message
        self.returncode = returncode
        self.stdout = stdout
        self.stderr = stderr
        self.cmd = cmd or []
        for k, v in data.items():
            setattr(self, k, v)

    def __str__(self):
        return f"{self.__class__.__name__}({self.message})"


class ClargparseNotFoundError(ParseError):
    """Clargparse executable not found/couldn't launch."""


class NonJSONError(ParseError):
    """stdout wasn't JSON data."""


class EmptyOutputError(ParseError):
    """No stdout output."""


class MissingSchemaArgumentError(ParseError):
    """No schema file provided."""


class MissingArgsError(ParseError):
    """No arguments to parse given."""


class SchemaOpenError(ParseError):
    """Could not open schema file."""


class SchemaValidationError(ParseError):
    """Schema was invalid."""


class UnknownArgumentError(ParseError):
    """Unknown argument."""


class MissingValueError(ParseError):
    """Missing value for option."""


class FlagGivenValueError(ParseError):
    """Flag was given a value."""


class InvalidIntError(ParseError):
    """Invalid integer passed."""


class InvalidFloatError(ParseError):
    """Invalid float passed."""


class MissingRequiredArgumentError(ParseError):
    """Missing a required argument."""


class TooManyPositionalsError(ParseError):
    """Too many positional arguments."""


class InvalidOptionTypeError(ParseError):
    """Invalid option type."""


class ClargparseUnknownFailure(ParseError):
    """Fallback error."""


_ERROR_MAP = [
    (
        re.compile(r"^unknown option:\s*(.+)$", re.I),
        UnknownArgumentError,
        ("option",),
    ),
    (
        re.compile(r"^missing value for option:\s*(.+)$", re.I),
        MissingValueError,
        ("option",),
    ),
    (
        re.compile(r"^flag takes no value:\s*(.+)$", re.I),
        FlagGivenValueError,
        ("option",),
    ),
    (re.compile(r"^invalid int for\s*(.+)$", re.I), InvalidIntError, ("name",)),
    (re.compile(r"^invalid float for\s*(.+)$", re.I), InvalidFloatError, ("name",)),
    (
        re.compile(r"^missing required argument:\s*(.+)$", re.I),
        MissingRequiredArgumentError,
        ("name",),
    ),
    (re.compile(r"^too many positional arguments$", re.I), TooManyPositionalsError, ()),
    (
        re.compile(r"^option type not allowed here:\s*(.+)$", re.I),
        InvalidOptionTypeError,
        ("option",),
    ),
    # CLI contract / schema front-end messages
    (
        re.compile(r"^missing --schema <file> cli argument$", re.I),
        MissingSchemaArgumentError,
        (),
    ),
    (
        re.compile(r"^provide args to parse after --$", re.I),
        MissingArgsError,
        (),
    ),
    (re.compile(r"^could not open schema file$", re.I), SchemaOpenError, ()),
    (re.compile(r"^schema:\s*(.+)$", re.I), SchemaValidationError, ("details",)),
]


def _classify(message, returncode):
    for rx, exc_cls, group_names in _ERROR_MAP:
        matched = rx.match(message)
        if matched:
            extras = {name: matched.group(i + 1) for i, name in enumerate(group_names)}
            return exc_cls(message=message, returncode=returncode, **extras)
    return ClargparseUnknownFailure(message=message, returncode=returncode)


class ParseResult(dict):
    """The result of a parse, which is essentially a dict with some extra methods."""

    def __init__(self, args):
        super().__init__(args)

    def _coerce(self, argument, convert, *, default, require_not_none):
        try:
            value = self[argument]
        except KeyError as error:
            if default is not None:
                return default
            if require_not_none:
                raise ValueError(f"Missing required argument: {argument}") from error
            return None

        if value is None:
            if default is not None:
                return default
            if require_not_none:
                raise ValueError(f"Argument is None: {argument}")
            return None

        try:
            return convert(value)
        except (TypeError, ValueError) as error:
            if default is not None:
                return default
            if require_not_none:
                raise ValueError(
                    f"Could not convert {argument!r} with {convert.__name__}"
                ) from error
        return None

    def get_as_str(self, argument, *, default=None, require_not_none=False):
        """Get an argument as a string.

        Parameters
        ----------
        argument : str
            Name of the argument
        default : str
            Default value if the argument cannot be gotten as a str
        require_not_none : bool
            Whether to raise a ValueError if the argument cannot be gotten as a str

        Returns
        -------
        str | None
            The argument as a str, or None if it cannot be converted to a str

        Raises
        ------
        ValueError
            If require_not_none is True and the argument cannot be gotten as a str
        """

        return self._coerce(
            argument, str, default=default, require_not_none=require_not_none
        )

    def get_as_int(self, argument, *, default=None, require_not_none=False):
        """Get an argument as an integer.

        Parameters
        ----------
        argument : str
            Name of the argument
        default : int
            Default value if the argument cannot be gotten as an int
        require_not_none : bool
            Whether to raise a ValueError if the argument cannot be gotten as an int

        Returns
        -------
        int | None
            The argument as an int, or None if it cannot be converted to an int

        Raises
        ------
        ValueError
            If require_not_none is True and the argument cannot be gotten as an int
        """

        return self._coerce(
            argument, int, default=default, require_not_none=require_not_none
        )

    def get_as_float(self, argument, *, default=None, require_not_none=False):
        """Get an argument as a string.

        Parameters
        ----------
        argument : str
            Name of the argument
        default : float
            Default value if the argument cannot be gotten as a float
        require_not_none : bool
            Whether to raise a ValueError if the argument cannot be gotten as a float

        Returns
        -------
        float | None
            The argument as a float, or None if it cannot be converted to a float

        Raises
        ------
        ValueError
            If require_not_none is True and the argument cannot be gotten as a float
        """

        return self._coerce(
            argument, float, default=default, require_not_none=require_not_none
        )

    def get_as_bool(self, argument, *, default=None, require_not_none=False):
        """Get an argument as a boolean.

        Parameters
        ----------
        argument : str
            Name of the argument
        default : bool
            Default value if the argument cannot be gotten as a bool
        require_not_none : bool
            Whether to raise a ValueError if the argument cannot be gotten as a bool

        Returns
        -------
        bool | None
            The argument as a bool, or None if it cannot be converted to a bool

        Raises
        ------
        ValueError
            If require_not_none is True and the argument cannot be gotten as a bool
        """

        return self._coerce(
            argument, _to_bool, default=default, require_not_none=require_not_none
        )

    def get_as_list(self, argument, *, of, default, require_not_none):
        """Get an argument as a list.

        Parameters
        ----------
        argument : str
            Name of the argument
        of : Callable[[Any], Any]
            The type of the list
        default : list | None
            Default value if the argument cannot be gotten as a list
        require_not_none : bool
            Whether to raise a ValueError if the argument cannot be gotten as a list

        Returns
        -------
        list | None
            The argument as a list, or None if it cannot be converted to a list

        Raises
        ------
        ValueError
            If require_not_none is True and the argument cannot be gotten as a list
        """

        def to_list(x):
            seq = x if isinstance(x, (list, tuple)) else [x]
            return [of(item) for item in seq]

        return self._coerce(
            argument, to_list, default=default, require_not_none=require_not_none
        )


def clargparse(  # pylint: disable=too-many-arguments
    schema_file, *, argv=None, executable="clargparse", timeout=None, env=None, cwd=None
):
    """Parse the arguments in sys.arg with the schema file given.
    On failure, raise a specific ParseError subclass.

    Parameters
    ----------
    schema_file : str
        File containing the argument schema
    argv : Sequence[str] | None
        Override for argv; leave empty to use sys.argv
    executable : str
        Override for the executable to run to parse the arguments to JSON;
        leave empty to use "clargparse"
    timeout : float | None
        An optional timeout for parsing
    env : dict | None
        Override for the env to run the executable in
    cwd : str | pathlib.Path | None
        Override for the cwd to run the executable in

    Returns
    -------
    dict
        JSON dict containing the argparse data

    Throws
    ------
    ParseError
        A ParseError subclass corresponding to an issue that went wrong
    """

    argv = list(argv) if argv is not None else sys.argv[1:]
    cmd = [executable, "--schema", str(schema_file), "--", *argv]

    try:
        process = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            check=False,
            timeout=timeout,
            env=env,
            cwd=str(cwd) if cwd else None,
        )
    except FileNotFoundError as error:
        raise ClargparseNotFoundError(
            f"Could not execute '{executable}': {error}", cmd=cmd
        ) from error
    except OSError as error:
        raise ClargparseNotFoundError(
            f"Failed to launch '{executable}': {error}", cmd=cmd
        ) from error

    stdout = process.stdout or ""
    stderr = process.stderr or ""
    returncode = process.returncode

    if not stdout.strip():
        if returncode == 0:
            raise EmptyOutputError(
                "clargparse produced no output (stdout empty).",
                returncode=returncode,
                stdout=stdout,
                stderr=stderr,
                cmd=cmd,
            )
        raise NonJSONError(
            f"clargparse failed with return code {returncode} and empty stdout."
            + f"\n--- stderr ---\n{stderr}",
            returncode=returncode,
            stdout=stdout,
            stderr=stderr,
            cmd=cmd,
        )

    try:
        payload = json.loads(stdout)
    except json.JSONDecodeError as error:
        raise NonJSONError(
            f"clargparse returned non-JSON output with return code {returncode}."
            + f"\n--- stdout ---\n{stdout}\n--- stderr ---\n{stderr}",
            returncode=returncode,
            stdout=stdout,
            stderr=stderr,
            cmd=cmd,
        ) from error

    if not isinstance(payload, dict) or "ok" not in payload:
        raise NonJSONError(
            f"clargparse returned unexpected JSON shape with return code {returncode}."
            + f"\n--- stdout ---\n{stdout}",
            returncode=returncode,
            stdout=stdout,
            stderr=stderr,
            cmd=cmd,
        )

    if not payload.get("ok", False):
        message = str(payload.get("error", "unknown error"))
        # thread context through
        err = _classify(message, returncode)
        err.stdout, err.stderr, err.cmd = stdout, stderr, cmd
        raise err

    return ParseResult(payload["args"])
