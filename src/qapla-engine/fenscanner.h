/**
 * @license
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * @author Volker Böhm
 * @copyright Copyright (c) 2021 Volker Böhm
 * @Overview
 * Scans a fen string
 */

#pragma once

#include "types.h"
#include <string>
#include <array>
#include <optional>

#include "movegenerator.h"

namespace QaplaInterface {
	class FenScanner {
	public:
		FenScanner() {
			error = true;
		}

		/**
		 * Parses a FEN string and sets up the board position
		 * @param fen The FEN string to parse
		 * @param position The board position to set up
		 * @param startPos The starting position in the FEN string (default: 0)
		 * @return The end position in the FEN string if successful, 0 otherwise
		 */
		size_t setBoard(const std::string& fen, QaplaMoveGenerator::MoveGenerator& position, size_t startPos = 0) {
			position.clear();
			std::string::const_iterator fenIterator = fen.begin() + startPos;
			error = false;

			scanPieceSector(fen, fenIterator, position);
			skipBlank(fen, fenIterator);
			scanSideToMove(fen, fenIterator, position);

			if (!error && skipBlank(fen, fenIterator)) {
				scanCastlingRights(fen, fenIterator, position);
			}

			if (!error && skipBlank(fen, fenIterator)) {
				scanEPField(fen, fenIterator, position);
			}

			if (!error && skipBlank(fen, fenIterator)) {
				scanHalfMovesWithouthPawnMoveOrCapture(fen, fenIterator, position);
			}

			if (!error && skipBlank(fen, fenIterator)) {
				scanFullMoves(fen, fenIterator, position);
			} else {
				position.setStartHalfmoves(position.isWhiteToMove() ? 0 : 1);
			}

			if (!error) {
				//position->finishBoardSetup();
			}

			return error ? 0 : static_cast<size_t>(fenIterator - fen.begin());
		}

	private:

		bool error;

		/**
		 * Scans the piece sector of a fen std::string
		 */
		void scanPieceSector(const std::string& fen, std::string::const_iterator& fenIterator, QaplaMoveGenerator::MoveGenerator& chessBoard) {

			int16_t file = 0;
			int16_t rank = 7;

			for (; fenIterator != fen.end() && !error && rank >= 0; ++fenIterator) {
				char curChar = *fenIterator;
				if (curChar == 0 || curChar == ' ') {
					break;
				}
				if (curChar == '/') {
					error = file != QaplaBasics::NORTH;
					file = 0;
					rank--;
				}
				else if (isPieceChar(curChar)) {
					auto square = computeSquare(static_cast<QaplaBasics::File>(file), static_cast<QaplaBasics::Rank>(rank));	
					if (square < QaplaBasics::A1 || square > QaplaBasics::H8) {
						error = true;
						break;
					}
					chessBoard.setPiece(square, QaplaBasics::charToPiece(curChar));
					file++;
				}
				else if (isColChar(curChar)) {
					file += (curChar - '0');
				}
				else {
					error = true;
				}
			}

			if (file != QaplaBasics::NORTH || rank != 0) {
				error = true;
			}

		}

		/**
		 * Skips a mandatory blank
		 */
		static bool skipBlank(const std::string& fen, std::string::const_iterator& fenIterator) {
			bool hasBlank = false;
			if (fenIterator != fen.end()) {
				if (*fenIterator == ' ') {
					++fenIterator;
					hasBlank = true;
				}
			}
			return hasBlank;
		}

		/**
		 * Scans the side to move, either "w" or "b", default white
		 */
		void scanSideToMove(const std::string& fen, std::string::const_iterator& fenIterator, QaplaMoveGenerator::MoveGenerator& chessBoard) {
			if (fenIterator != fen.end()) {
				chessBoard.setWhiteToMove(*fenIterator == 'w');
				if (*fenIterator != 'w' && *fenIterator != 'b') {
					error = true;
				}
				++fenIterator;
			}
		}

		/**
		 * Scans the castling rights section, in any order: 'K', 'Q' for white rights and 'k', 'q' for black rights
		 * (for Chess960 X-FEN: the outermost rook on that side of the king), the file of the rook 'A'-'H' for white
		 * and 'a'-'h' for black (Chess960 Shredder-FEN, or the inner rook of X-FEN), or '-' for no castling rights.
		 * A missing field gives every right. The start squares of king and rooks follow from the pieces on the board;
		 * a right without its rook, or with the king off its back rank, is dropped.
		 */
		void scanCastlingRights(const std::string& fen, std::string::const_iterator& fenIterator, QaplaMoveGenerator::MoveGenerator& chessBoard) {
			std::string rights;
			if (fenIterator == fen.end()) {
				rights = "KQkq";
			}
			else if (*fenIterator == '-') {
				++fenIterator;
			}
			else {
				for (; fenIterator != fen.end() && *fenIterator != ' '; ++fenIterator) {
					const char rightChar = *fenIterator;
					const bool known = rightChar == 'K' || rightChar == 'Q' || rightChar == 'k' || rightChar == 'q' ||
						(rightChar >= 'A' && rightChar <= 'H') || (rightChar >= 'a' && rightChar <= 'h');
					if (!known) {
						error = true;
						return;
					}
					rights += rightChar;
				}
				if (rights.empty()) {
					error = true;
					return;
				}
			}
			setUpCastling<QaplaBasics::WHITE>(rights, chessBoard);
			setUpCastling<QaplaBasics::BLACK>(rights, chessBoard);
		}

		/**
		 * Sets the castling rights of one color and, when they differ from standard chess, the start squares of king
		 * and rooks (Chess960)
		 */
		template <QaplaBasics::Piece COLOR>
		static void setUpCastling(const std::string& rights, QaplaMoveGenerator::MoveGenerator& chessBoard) {
			using namespace QaplaBasics;
			const Rank backRank = COLOR == WHITE ? Rank::R1 : Rank::R8;
			const Piece rook = Piece(ROOK + COLOR);
			const Square kingSquare = chessBoard.getKingSquare<COLOR>();
			if (chessBoard[kingSquare] != Piece(KING + COLOR) || getRank(kingSquare) != backRank) {
				return;
			}
			const File kingFile = getFile(kingSquare);
			std::optional<File> kingRookFile;
			std::optional<File> queenRookFile;
			const char kingSideChar = COLOR == WHITE ? 'K' : 'k';
			const char queenSideChar = COLOR == WHITE ? 'Q' : 'q';
			const char firstFileChar = COLOR == WHITE ? 'A' : 'a';

			for (const char rightChar : rights) {
				if (rightChar == kingSideChar) {
					for (File file = File::H; file > kingFile; --file) {
						if (chessBoard[computeSquare(file, backRank)] == rook) {
							kingRookFile = file;
							break;
						}
					}
				}
				else if (rightChar == queenSideChar) {
					for (File file = File::A; file < kingFile; ++file) {
						if (chessBoard[computeSquare(file, backRank)] == rook) {
							queenRookFile = file;
							break;
						}
					}
				}
				else if (rightChar >= firstFileChar && rightChar < firstFileChar + 8) {
					const auto file = File(rightChar - firstFileChar);
					if (chessBoard[computeSquare(file, backRank)] != rook || file == kingFile) {
						continue;
					}
					if (file > kingFile) {
						kingRookFile = file;
					}
					else {
						queenRookFile = file;
					}
				}
			}
			if (!kingRookFile && !queenRookFile) {
				return;
			}
			const Square kingRookStart = computeSquare(kingRookFile.value_or(File::H), backRank);
			const Square queenRookStart = computeSquare(queenRookFile.value_or(File::A), backRank);
			if (kingFile != File::E || getFile(kingRookStart) != File::H || getFile(queenRookStart) != File::A) {
				chessBoard.setCastlingStartSquares(COLOR, kingSquare, kingRookStart, queenRookStart);
			}
			chessBoard.setCastlingRight(COLOR, true, kingRookFile.has_value());
			chessBoard.setCastlingRight(COLOR, false, queenRookFile.has_value());
		}

		/**
		 * Scans an EN-Passant-Field
		 */
		void scanEPField(const std::string& fen, std::string::const_iterator& fenIterator, QaplaMoveGenerator::MoveGenerator& chessBoard) {
			int epFile = -1;
			int epRank = -1;
			if (fenIterator != fen.end() && *fenIterator == '-') {
				++fenIterator;
				return;
			}
			if (fenIterator != fen.end() && *fenIterator >= 'a' && *fenIterator <= 'h') {
				epFile = *fenIterator - 'a';
				++fenIterator;
			}
			if (fenIterator != fen.end() && (*fenIterator == '3' || *fenIterator == '6')) {
				epRank = *fenIterator - '1';
				++fenIterator;
			}
			if (epFile != -1 && epRank != -1) {
				auto rank = static_cast<QaplaBasics::Rank>(epRank);
				// we use the position of the pawn to be captured and not the target square of the capturing pawn
				if (rank == QaplaBasics::Rank::R3) {
					rank = QaplaBasics::Rank::R4; 
				}
				else if (rank == QaplaBasics::Rank::R6) {
					rank = QaplaBasics::Rank::R5; 
				}
				auto epSquare = computeSquare(static_cast<QaplaBasics::File>(epFile), rank);
				chessBoard.setEP(epSquare);
			}
			else {
				// No legal EN-Passant-Field found
				error = true;
			}
		}

		/**
		 * Scans a positive integer in the fen
		 */
		static uint32_t scanInteger(const std::string& fen, std::string::const_iterator& fenIterator) {
			uint32_t result = 0;
			while (fenIterator != fen.end() && *fenIterator >= '0' && *fenIterator <= '9') {
				result *= 10;
				result += static_cast<uint32_t>(*fenIterator - '0');
				++fenIterator;
			}
			return result;
		}

		void scanHalfMovesWithouthPawnMoveOrCapture(const std::string& fen, std::string::const_iterator& fenIterator, 
			QaplaMoveGenerator::MoveGenerator& chessBoard) {
			chessBoard.setHalfmovesWithoutPawnMoveOrCapture(static_cast<uint8_t>(scanInteger(fen, fenIterator)));
		}

		void scanFullMoves(const std::string& fen, std::string::const_iterator& fenIterator, 
			QaplaMoveGenerator::MoveGenerator& chessBoard) {
			auto fullmoves = scanInteger(fen, fenIterator);
			// fullmoves are not 0 indexed
			if (fullmoves > 0)
			{
				fullmoves--;
			}
			auto halfmoves = fullmoves * 2 + (chessBoard.isWhiteToMove() ? 0 : 1);
			chessBoard.setStartHalfmoves(halfmoves);
		}

		static bool isPieceChar(char pieceChar) {
			std::string supportedChars = "PpNnBbRrQqKk";
			return supportedChars.find(pieceChar) != std::string::npos;
		}

		static bool isColChar(char colChar) {
			std::string supportedChars = "12345678";
			return supportedChars.find(colChar) != std::string::npos;
		}

	};
}
