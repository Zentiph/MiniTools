# pylint: disable=all

from __future__ import annotations

from pathlib import Path
from typing import Any, Callable, Dict, Literal, Sequence, TypeVar, Union, overload

BaseArgumentType = Union[bool, str, int, float]
Argument = Union[BaseArgumentType, list[BaseArgumentType]]

T = TypeVar("T")

class ParseError(Exception):
    message: str
    returncode: int | None
    stdout: str
    stderr: str
    cmd: list[str] | None

    def __init__(
        self,
        message: str,
        returncode: int | None = ...,
        *,
        stdout: str = "",
        stderr: str = "",
        cmd: list[str] | None = None,
        **data: Any,
    ) -> None: ...
    def __str__(self) -> str: ...

class ClargparseNotFoundError(ParseError): ...
class NonJSONError(ParseError): ...
class EmptyOutputError(ParseError): ...
class MissingSchemaArgumentError(ParseError): ...
class MissingArgsError(ParseError): ...
class SchemaOpenError(ParseError): ...

class SchemaValidationError(ParseError):
    details: str

class UnknownArgumentError(ParseError):
    option: str

class MissingValueError(ParseError):
    option: str

class FlagGivenValueError(ParseError):
    option: str

class InvalidIntError(ParseError):
    name: str

class InvalidFloatError(ParseError):
    name: str

class MissingRequiredArgumentError(ParseError):
    name: str

class TooManyPositionalsError(ParseError): ...
class InvalidOptionTypeError(ParseError): ...
class ClargparseUnknownFailure(ParseError): ...

class ParseResult(dict):
    def __init__(self, args: Dict[str, Argument]) -> None: ...
    @overload
    def get_as_str(
        self, argument: str, *, require_not_none: Literal[False] = False
    ) -> str | None: ...
    @overload
    def get_as_str(self, argument: str, *, default: str) -> str: ...
    @overload
    def get_as_str(self, argument: str, *, require_not_none: Literal[True]) -> str: ...
    @overload
    def get_as_int(
        self, argument: str, *, require_not_none: Literal[False] = False
    ) -> int | None: ...
    @overload
    def get_as_int(self, argument: str, *, default: int) -> int: ...
    @overload
    def get_as_int(self, argument: str, *, require_not_none: Literal[True]) -> int: ...
    @overload
    def get_as_float(
        self, argument: str, *, require_not_none: Literal[False] = False
    ) -> float | None: ...
    @overload
    def get_as_float(self, argument: str, *, default: float) -> float: ...
    @overload
    def get_as_float(
        self, argument: str, *, require_not_none: Literal[True]
    ) -> float: ...
    @overload
    def get_as_bool(
        self, argument: str, *, require_not_none: Literal[False] = False
    ) -> bool | None: ...
    @overload
    def get_as_bool(self, argument: str, *, default: bool) -> bool: ...
    @overload
    def get_as_bool(
        self, argument: str, *, require_not_none: Literal[True]
    ) -> bool: ...
    @overload
    def get_as_list(
        self,
        argument: str,
        *,
        of: Callable[[Any], Any] = str,
        require_not_none: Literal[False] = False,
    ) -> bool | None: ...
    @overload
    def get_as_list(self, argument: str, *, default: list) -> bool: ...
    @overload
    def get_as_list(
        self, argument: str, *, require_not_none: Literal[True]
    ) -> bool: ...

def clargparse(
    schema_file: str,
    *,
    argv: Sequence[str] | None = ...,
    executable: str = "clargparse",
    timeout: float | None = None,
    env: dict | None = None,
    cwd: str | Path | None = None,
) -> ParseResult: ...
