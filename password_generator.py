"""Quick and easy password generator."""

from math import log2
from secrets import choice
from string import ascii_letters, digits, punctuation
from sys import stderr

from clargparser.clargparse import clargparse, ParseError

ALPHABET = ascii_letters + digits + punctuation
AMBIGUOUS = "O0Il1|`'\"{}[]()<>.,;:"


class EmptyAlphabetError(Exception):
    """Raised when the final alphabet is empty after exclusions."""


def exclude_from_alphabet(characters: str | None, base: str = ALPHABET) -> str:
    """Exclude characters from the base alphabet.

    Parameters
    ----------
    characters : str
        A string of characters to exclude
    base : str
        The base alphabet to start with

    Returns
    -------
    str
        The base alphabet minus the excluded characters
    """

    if not characters:
        return base

    not_allowed = set(characters)
    return "".join(char for char in base if char not in not_allowed)


def generate_password(length: int, alphabet: str) -> str:
    """Generate a random password with a given length and alphabet.

    Parameters
    ----------
    length : int
        Length of the password
    alphabet : str
        The alphabet of symbols to use

    Returns
    -------
    str
        Password
    """

    if length <= 0:
        raise ValueError("Password length must be greater than 0")
    if not alphabet:
        raise EmptyAlphabetError("Alphabet became empty after exclusions.")

    return "".join(choice(alphabet) for _ in range(length))


def entropy_bits(length: int, alphabet_size: int) -> float:
    """Estimate the entropy in bits for uniformly random passwords.

    Parameters
    ----------
    length : int
        Length of the password
    alphabet_size : int
        Size of the alphabet

    Returns
    -------
    float
        The entropy of the password
    """

    return 0.0 if alphabet_size <= 1 else length * log2(alphabet_size)


def main():
    """Main entrypoint. Read command line arguments, generate the password, and print it."""

    try:
        argv = clargparse("schemas/password_generator.csv")
    except ParseError as error:
        print(f"Error parsing arguments: {error}", file=stderr)
        exit(2)  # pylint: disable=consider-using-sys-exit

    length = argv.get_as_int("length", require_not_none=True)
    excluded = argv.get_as_str("exclude")
    count = argv.get_as_int("count", require_not_none=True)
    quiet = argv.get_as_bool("quiet")
    unambiguous = argv.get_as_bool("unambiguous")

    base = ALPHABET
    if unambiguous:
        base = exclude_from_alphabet(AMBIGUOUS, base)

    alphabet = exclude_from_alphabet(excluded, base)

    bits = entropy_bits(length, len(alphabet))
    outputs = [generate_password(length, alphabet) for _ in range(count)]

    if quiet:
        print("\n".join(outputs))
    else:
        print(
            f"Generated {'passwords' if count > 1 else 'password'} "
            + f"(~{bits:.1f} bits using {len(alphabet)} symbols):"
        )
        print(*outputs, sep="\n")


if __name__ == "__main__":
    main()
